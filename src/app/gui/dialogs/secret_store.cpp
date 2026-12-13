// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/secret_store.h"

#include <qt6keychain/keychain.h>

#include <utility>

namespace jetsked::gui {

KeychainSecretStore::KeychainSecretStore(QString service) : m_service(std::move(service)) {}

void KeychainSecretStore::read(const QString &key, QObject *context, ReadCallback done)
{
    auto *job = new QKeychain::ReadPasswordJob(m_service); // deletes itself after finished()
    job->setAutoDelete(true);
    job->setKey(key);
    if (context && done)
        QObject::connect(job, &QKeychain::Job::finished, context,
                         [done = std::move(done)](QKeychain::Job *j) {
                             if (j->error() == QKeychain::NoError)
                                 done(static_cast<QKeychain::ReadPasswordJob *>(j)->textData(), {});
                             else if (j->error() == QKeychain::EntryNotFound)
                                 done(std::nullopt, {});
                             else
                                 done(std::nullopt, j->errorString());
                         });
    job->start();
}

void KeychainSecretStore::write(const QString &key, const QString &value, QObject *context,
                                WriteCallback done)
{
    QKeychain::Job *job = nullptr;
    if (value.isEmpty()) {
        job = new QKeychain::DeletePasswordJob(m_service);
    } else {
        auto *w = new QKeychain::WritePasswordJob(m_service);
        w->setTextData(value);
        job = w;
    }
    job->setAutoDelete(true);
    job->setKey(key);
    if (context && done)
        QObject::connect(
            job, &QKeychain::Job::finished, context, [done = std::move(done)](QKeychain::Job *j) {
                // deleting an entry that is not there is fine
                const bool ok = j->error() == QKeychain::NoError || j->error() == QKeychain::EntryNotFound;
                done(ok ? QString() : j->errorString());
            });
    job->start();
}

void MemorySecretStore::read(const QString &key, QObject *context, ReadCallback done)
{
    if (!context || !done)
        return;
    const auto it = m_entries.constFind(key);
    if (it == m_entries.cend())
        done(std::nullopt, {});
    else
        done(*it, {});
}

void MemorySecretStore::write(const QString &key, const QString &value, QObject *context, WriteCallback done)
{
    if (value.isEmpty())
        m_entries.remove(key);
    else
        m_entries.insert(key, value);
    if (context && done)
        done({});
}

void applySecretChanges(SecretStore &store, const SecretChanges &changes)
{
    if (changes.thunderforest_api_key)
        store.write(QString(secret_keys::kThunderforestApiKey), *changes.thunderforest_api_key, nullptr, {});
    if (changes.opensky_client_secret)
        store.write(QString(secret_keys::kOpenSkyClientSecret), *changes.opensky_client_secret, nullptr, {});
}

} // namespace jetsked::gui
