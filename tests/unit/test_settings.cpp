// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/settings.h"

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>

using jetsked::Settings;

TEST_CASE("missing settings file gives defaults", "[core][settings]")
{
    const QTemporaryDir tmp;
    auto s = Settings::load(tmp.filePath("none.ini"));
    REQUIRE(s.has_value());
    CHECK(*s == Settings{});
}

TEST_CASE("settings round-trip", "[core][settings]")
{
    const QTemporaryDir tmp;
    const QString file = tmp.filePath("sub/dir/jetsked.ini");
    REQUIRE(Settings{}.save(file).has_value());
    auto s = Settings::load(file);
    REQUIRE(s.has_value());
    CHECK(s->version == Settings::kCurrentVersion);
}

TEST_CASE("settings from a newer JetSked are rejected", "[core][settings]")
{
    const QTemporaryDir tmp;
    const QString file = tmp.filePath("jetsked.ini");
    QFile f(file);
    REQUIRE(f.open(QIODevice::WriteOnly));
    f.write("[General]\nversion=999\n");
    f.close();
    auto s = Settings::load(file);
    REQUIRE_FALSE(s.has_value());
    CHECK(s.error().message.contains("newer"));
}
