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

TEST_CASE("elevation defaults point at the JetSked mirror", "[core][settings]")
{
    const Settings s;
    CHECK(s.elevation_mirror_url == u"https://qrz.lt/ly2en/elevation/v1/");
    CHECK(s.elevation_model == u"glo90");
}

TEST_CASE("elevation settings are validated on load", "[core][settings]")
{
    const QTemporaryDir tmp;
    const QString file = tmp.filePath("jetsked.ini");
    const auto load = [&](const char *ini) {
        QFile f(file);
        REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(ini);
        f.close();
        auto s = Settings::load(file);
        REQUIRE(s.has_value());
        return *s;
    };

    Settings s = load("[elevation]\nmirror=https://example.org/dem\nmodel=glo30\n");
    CHECK(s.elevation_mirror_url == u"https://example.org/dem/");
    CHECK(s.elevation_model == u"glo30");

    s = load("[elevation]\nmirror=http://example.org/dem/\nmodel=aster1\n");
    CHECK(s.elevation_mirror_url == jetsked::kDefaultElevationMirrorUrl); // plain HTTP refused
    CHECK(s.elevation_model == jetsked::kDefaultElevationModel);

    s = load("[elevation]\nmirror=https://user:pw@example.org/\n");
    CHECK(s.elevation_mirror_url == jetsked::kDefaultElevationMirrorUrl);

    Settings custom;
    custom.elevation_mirror_url = QStringLiteral("https://mirror.example/v1/");
    custom.elevation_model = QStringLiteral("globe");
    REQUIRE(custom.save(file).has_value());
    CHECK(Settings::load(file).value() == custom);
}

TEST_CASE("server settings keep upstream's defaults and are validated", "[core][settings]")
{
    const Settings d;
    CHECK(d.server_name == u"AS");
    CHECK(d.server_udp_port == 9872);
    CHECK(d.web_address == u"127.0.0.1"); // upstream bound to every interface
    CHECK(d.web_port == 9880);

    const QTemporaryDir tmp;
    const QString file = tmp.filePath("jetsked.ini");
    const auto load = [&](const char *ini) {
        QFile f(file);
        REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(ini);
        f.close();
        return Settings::load(file).value();
    };
    Settings s = load("[server]\nname=AS2\nudp_port=9873\nweb_address=0.0.0.0\nweb_port=8080\n");
    CHECK(s.server_name == u"AS2");
    CHECK(s.server_udp_port == 9873);
    CHECK(s.web_address == u"0.0.0.0");
    CHECK(s.web_port == 8080);

    s = load("[server]\nname=\"A S\"\nudp_port=70000\nweb_port=0\n");
    CHECK(s.server_name == u"AS");
    CHECK(s.server_udp_port == 9872);
    CHECK(s.web_port == 9880);

    Settings custom;
    custom.server_name = QStringLiteral("JS");
    custom.web_port = 9999;
    REQUIRE(custom.save(file).has_value());
    CHECK(Settings::load(file).value() == custom);
}
