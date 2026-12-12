// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/database.h"

#include <catch2/catch_test_macros.hpp>

#include <QSqlQuery>
#include <QTemporaryDir>
#include <QVariant>

#include <array>

using jetsked::Database;
using jetsked::Migration;

namespace {
// A function, not a static: QString construction could throw during static init.
std::array<Migration, 2> migrations()
{
    return {{
        {.version = 1, .sql = "CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT NOT NULL)"},
        {.version = 2, .sql = "ALTER TABLE t ADD COLUMN LastUpdated INTEGER; CREATE INDEX t_name ON t(name)"},
    }};
}
} // namespace

TEST_CASE("migrations run forward and set user_version", "[core][database]")
{
    const QTemporaryDir tmp;
    const QString path = tmp.filePath("test.db3");
    const auto steps = migrations();

    {
        auto db = Database::open(path, std::span(steps).first(1));
        REQUIRE(db.has_value());
        CHECK(db->userVersion() == 1);
        QSqlQuery q(db->handle());
        REQUIRE(q.exec("INSERT INTO t (name) VALUES ('a')"));
    }
    {
        auto db = Database::open(path, steps);
        REQUIRE(db.has_value());
        CHECK(db->userVersion() == 2);
        QSqlQuery q(db->handle());
        REQUIRE(q.exec("SELECT name, LastUpdated FROM t"));
        REQUIRE(q.next());
        CHECK(q.value(0).toString() == "a");

        REQUIRE(q.exec("PRAGMA journal_mode"));
        REQUIRE(q.next());
        CHECK(q.value(0).toString() == "wal");
    }
}

TEST_CASE("a database newer than the code is refused", "[core][database]")
{
    const QTemporaryDir tmp;
    const QString path = tmp.filePath("test.db3");
    const auto steps = migrations();
    REQUIRE(Database::open(path, steps).has_value());
    auto db = Database::open(path, std::span(steps).first(1));
    REQUIRE_FALSE(db.has_value());
    CHECK(db.error().message.contains("newer"));
}

TEST_CASE("a failing migration rolls back", "[core][database]")
{
    const QTemporaryDir tmp;
    const std::array<Migration, 2> bad{{
        {.version = 1, .sql = "CREATE TABLE ok (id INTEGER)"},
        {.version = 2, .sql = "CREATE TABLE half (id INTEGER); THIS IS NOT SQL"},
    }};
    const auto db = Database::open(tmp.filePath("bad.db3"), bad);
    REQUIRE_FALSE(db.has_value());

    auto again = Database::open(tmp.filePath("bad.db3"), std::span(bad).first(1));
    REQUIRE(again.has_value());
    CHECK(again->userVersion() == 1);
    QSqlQuery q(again->handle());
    REQUIRE(q.exec("SELECT count(*) FROM sqlite_master WHERE name = 'half'"));
    REQUIRE(q.next());
    CHECK(q.value(0).toInt() == 0);
}

TEST_CASE("migration versions must be consecutive", "[core][database]")
{
    const QTemporaryDir tmp;
    const std::array<Migration, 1> gap{{{.version = 2, .sql = "CREATE TABLE x (id INTEGER)"}}};
    CHECK_FALSE(Database::open(tmp.filePath("gap.db3"), gap).has_value());
}
