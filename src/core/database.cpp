// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/core/database.h"

#include "jetsked/core/logging.h"

#include <QAtomicInteger>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringLiteral>
#include <QThread>
#include <QVariant>

#include <utility>

namespace jetsked {

namespace {

QAtomicInteger<quint64> g_connectionCounter;

Result<void> exec(QSqlDatabase &db, const QString &sql)
{
    QSqlQuery query(db);
    if (!query.exec(sql))
        return fail(QStringLiteral("SQL failed: %1 (%2)").arg(sql, query.lastError().text()));
    return {};
}

Result<int> readUserVersion(QSqlDatabase &db)
{
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
        return fail(QStringLiteral("cannot read user_version: %1").arg(query.lastError().text()));
    return query.value(0).toInt();
}

Result<void> migrate(QSqlDatabase &db, std::span<const Migration> migrations)
{
    auto current = readUserVersion(db);
    if (!current)
        return std::unexpected(current.error());

    const int target = migrations.empty() ? 0 : migrations.back().version;
    if (*current > target)
        return fail(QStringLiteral("database %1 has schema version %2, newer than supported %3")
                        .arg(db.databaseName())
                        .arg(*current)
                        .arg(target));

    for (std::size_t i = 0; i < migrations.size(); ++i) {
        const Migration &m = migrations[i];
        if (m.version != static_cast<int>(i) + 1)
            return fail(QStringLiteral("migration versions must be 1, 2, 3, ...; got %1 at index %2")
                            .arg(m.version)
                            .arg(i));
        if (m.version <= *current)
            continue;

        if (!db.transaction())
            return fail(QStringLiteral("cannot begin transaction: %1").arg(db.lastError().text()));
        for (const QString &stmt : m.sql.split(u';', Qt::SkipEmptyParts)) {
            if (stmt.trimmed().isEmpty())
                continue;
            if (auto r = exec(db, stmt); !r) {
                db.rollback();
                return r;
            }
        }
        if (auto r = exec(db, QStringLiteral("PRAGMA user_version = %1").arg(m.version)); !r) {
            db.rollback();
            return r;
        }
        if (!db.commit())
            return fail(QStringLiteral("cannot commit migration %1: %2")
                            .arg(m.version)
                            .arg(db.lastError().text()));
        qCInfo(jetsked_core) << "migrated" << db.databaseName() << "to schema version" << m.version;
    }
    return {};
}

} // namespace

Result<Database> Database::open(const QString &path, std::span<const Migration> migrations)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(QStringLiteral("cannot create directory for %1").arg(path));

    const QString name = QStringLiteral("jetsked-%1-%2")
                             .arg(reinterpret_cast<quintptr>(QThread::currentThreadId()))
                             .arg(++g_connectionCounter);
    Database database(name);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        if (!db.isValid())
            return fail(QStringLiteral("Qt SQLite driver (QSQLITE) is not available"));
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
        if (!db.open())
            return fail(QStringLiteral("cannot open %1: %2").arg(path, db.lastError().text()));

        for (const char *pragma : {"PRAGMA journal_mode = WAL", "PRAGMA foreign_keys = ON",
                                   "PRAGMA synchronous = NORMAL"}) {
            if (auto r = exec(db, QString::fromLatin1(pragma)); !r)
                return std::unexpected(r.error());
        }
        if (auto r = migrate(db, migrations); !r)
            return std::unexpected(r.error());
    }
    return database;
}

Database::Database(QString connectionName) : m_connectionName(std::move(connectionName)) {}

Database::Database(Database &&other) noexcept
    : m_connectionName(std::exchange(other.m_connectionName, QString()))
{
}

Database &Database::operator=(Database &&other) noexcept
{
    if (this != &other) {
        close();
        m_connectionName = std::exchange(other.m_connectionName, QString());
    }
    return *this;
}

Database::~Database()
{
    close();
}

void Database::close()
{
    if (m_connectionName.isEmpty())
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
    m_connectionName.clear();
}

QSqlDatabase Database::handle() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

int Database::userVersion() const
{
    QSqlDatabase db = handle();
    auto v = readUserVersion(db);
    return v ? *v : -1;
}

} // namespace jetsked
