// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include "jetsked/core/result.h"

#include <QSqlDatabase>
#include <QString>

#include <span>

namespace jetsked {

/// One forward-only schema step. Versions start at 1 and must be consecutive.
struct Migration {
    int version;
    QString sql; ///< one or more statements separated by ';'
};

/// A SQLite connection owned by the calling thread (AGENTS.md §2: one
/// connection per thread, WAL mode).
///
/// Qt SQL connections must not cross threads, so each thread opens its own
/// Database for the same file. Opening applies pending migrations inside a
/// transaction and records the schema version in `PRAGMA user_version`.
class Database {
public:
    /// Opens (creating if needed) `path` and migrates it to the last version
    /// in `migrations`. Fails if the file is newer than the migrations know.
    [[nodiscard]] static Result<Database> open(const QString &path,
                                               std::span<const Migration> migrations = {});

    Database(Database &&other) noexcept;
    Database &operator=(Database &&other) noexcept;
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;
    ~Database();

    /// The underlying connection, for QSqlQuery. Use only on the opening thread.
    [[nodiscard]] QSqlDatabase handle() const;

    [[nodiscard]] int userVersion() const;

private:
    explicit Database(QString connectionName);
    void close();

    QString m_connectionName;
};

} // namespace jetsked
