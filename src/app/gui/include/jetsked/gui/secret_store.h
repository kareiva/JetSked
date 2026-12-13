// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Secrets (API keys, client secrets) live in the desktop keyring, never in
// the settings file (AGENTS.md §5). SecretStore hides QtKeychain behind an
// interface so tests use MemorySecretStore and never touch a real keyring.

#include <QHash>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>

namespace jetsked::gui {

/// Keyring service name: the application ID.
inline constexpr QLatin1StringView kSecretService{"io.github.kareiva.JetSked"};

/// Keys of the secrets JetSked keeps.
namespace secret_keys {
inline constexpr QLatin1StringView kThunderforestApiKey{"map/thunderforest_api_key"};
inline constexpr QLatin1StringView kOpenSkyClientSecret{"planefeeds/opensky/client_secret"};
inline constexpr QLatin1StringView kKstPassword{"chat/on4kst/password"};
} // namespace secret_keys

class SecretStore {
public:
    /// \p value is nullopt when no secret is stored; \p error is non-empty
    /// when the keyring failed (never contains the secret).
    using ReadCallback = std::function<void(const std::optional<QString> &value, const QString &error)>;
    using WriteCallback = std::function<void(const QString &error)>;

    SecretStore() = default;
    SecretStore(const SecretStore &) = delete;
    SecretStore &operator=(const SecretStore &) = delete;
    SecretStore(SecretStore &&) = delete;
    SecretStore &operator=(SecretStore &&) = delete;
    virtual ~SecretStore() = default;

    /// Read \p key. \p done runs on \p context's thread, and not at all if
    /// \p context is destroyed first. It may run before read() returns.
    virtual void read(const QString &key, QObject *context, ReadCallback done) = 0;
    /// Store \p value under \p key; an empty value deletes the entry.
    /// \p context and \p done may be null (fire and forget).
    virtual void write(const QString &key, const QString &value, QObject *context, WriteCallback done) = 0;
};

/// The desktop keyring (libsecret/KWallet) through QtKeychain. Asynchronous;
/// the GUI thread never blocks on it.
class KeychainSecretStore final : public SecretStore {
public:
    explicit KeychainSecretStore(QString service = QString(kSecretService));
    void read(const QString &key, QObject *context, ReadCallback done) override;
    void write(const QString &key, const QString &value, QObject *context, WriteCallback done) override;

private:
    QString m_service;
};

/// Keeps secrets in memory only, answering synchronously. For tests, and as
/// a fallback when no keyring is available (secrets then last one session).
class MemorySecretStore final : public SecretStore {
public:
    void read(const QString &key, QObject *context, ReadCallback done) override;
    void write(const QString &key, const QString &value, QObject *context, WriteCallback done) override;

    [[nodiscard]] const QHash<QString, QString> &entries() const noexcept { return m_entries; }

private:
    QHash<QString, QString> m_entries;
};

/// Secrets edited in a dialog: a set member means "changed to this value"
/// (empty: delete); nullopt means "leave as it is".
struct SecretChanges {
    std::optional<QString> thunderforest_api_key;
    std::optional<QString> opensky_client_secret;
    std::optional<QString> kst_password;

    [[nodiscard]] bool empty() const noexcept
    {
        return !thunderforest_api_key && !opensky_client_secret && !kst_password;
    }
    bool operator==(const SecretChanges &) const = default;
};

/// Write every changed secret to \p store (fire and forget).
void applySecretChanges(SecretStore &store, const SecretChanges &changes);

} // namespace jetsked::gui
