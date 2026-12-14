// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/settings.h"

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QSettings>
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

TEST_CASE("station, map and plane settings round-trip and are validated", "[core][settings]")
{
    const QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("jetsked.ini"));
    jetsked::Settings s;
    s.my_call = QStringLiteral("XX1AA");
    s.my_loc = QStringLiteral("KO24pq");
    s.dx_call = QStringLiteral("XX2BB");
    s.dx_loc = QStringLiteral("JO62qm");
    s.band = QStringLiteral("B432M");
    s.map_provider = QStringLiteral("opentopomap");
    s.feed_url = QStringLiteral("http://192.0.2.4/dump1090");
    s.accepted_terms = {QStringLiteral("adsb.lol/1.0")};
    s.feeds_enabled = {QStringLiteral("adsblol"), QStringLiteral("opensky")};
    s.opensky_client_id = QStringLiteral("xx-client");
    s.opensky_radius_km = 400;
    s.opensky_interval_s = 300;
    s.planes_max_alt_m = 11'000.0;
    s.elevation_pending_area = jetsked::geo::GeoRect{
        .min_lat_deg = 50.5, .min_lon_deg = 15.25, .max_lat_deg = 59.75, .max_lon_deg = 35.0};
    REQUIRE(s.save(file));
    const auto back = jetsked::Settings::load(file);
    REQUIRE(back);
    CHECK(*back == s);

    {
        QSettings ini(file, QSettings::IniFormat);
        ini.setValue(QStringLiteral("station/my_call"), QStringLiteral("not a call"));
        ini.setValue(QStringLiteral("station/my_loc"), QStringLiteral("ZZ99"));
        ini.setValue(QStringLiteral("station/band"), QStringLiteral("B145M"));
        ini.setValue(QStringLiteral("planes/feed_url"), QStringLiteral("file:///etc/passwd"));
        ini.setValue(QStringLiteral("planes/max_alt_m"), 99'999);
        ini.setValue(QStringLiteral("planes/opensky_radius_km"), 20);
        ini.setValue(QStringLiteral("planes/opensky_interval_s"), QStringLiteral("often"));
    }
    const auto bad = jetsked::Settings::load(file);
    REQUIRE(bad);
    CHECK(bad->my_call.isEmpty());
    CHECK(bad->my_loc.isEmpty());
    CHECK(bad->band == u"B144M");
    CHECK(bad->feed_url.isEmpty());
    CHECK(bad->planes_max_alt_m == 12'200.0);
    CHECK(bad->opensky_radius_km == 250);
    CHECK(bad->opensky_interval_s == 120);

    // no feed switched on stays that way; unknown feed keys are dropped
    jetsked::Settings off = *bad;
    off.feeds_enabled.clear();
    REQUIRE(off.save(file));
    CHECK(jetsked::Settings::load(file)->feeds_enabled.isEmpty());
    {
        QSettings ini(file, QSettings::IniFormat);
        ini.setValue(
            QStringLiteral("planes/feeds"),
            QStringList{QStringLiteral("opensky"), QStringLiteral("flightradar"), QStringLiteral("opensky")});
    }
    CHECK(jetsked::Settings::load(file)->feeds_enabled == QStringList{QStringLiteral("opensky")});
    CHECK(jetsked::Settings().feeds_enabled.isEmpty());
    CHECK(bad->elevation_pending_area); // untouched above

    // a finished download is removed from the file
    jetsked::Settings done = *bad;
    done.elevation_pending_area.reset();
    REQUIRE(done.save(file));
    CHECK_FALSE(jetsked::Settings::load(file)->elevation_pending_area);
    {
        QSettings ini(file, QSettings::IniFormat);
        ini.setValue(QStringLiteral("elevation/pending_area"), QStringLiteral("1,2,x,4"));
    }
    CHECK_FALSE(jetsked::Settings::load(file)->elevation_pending_area);
}

TEST_CASE("rotator and rig settings default to local hamlib daemons and are validated", "[core][settings]")
{
    const Settings d;
    CHECK(d.rotator_host == u"127.0.0.1");
    CHECK(d.rotator_port == 4533); // rotctld's default
    CHECK(d.rotator_interval_s == 5);
    CHECK(d.rotator_min_angle_deg == 5.0);
    CHECK_FALSE(d.rotator_elevation);
    CHECK(d.rig_host == u"127.0.0.1");
    CHECK(d.rig_port == 4532); // rigctld's default

    const QTemporaryDir tmp;
    const QString file = tmp.filePath("jetsked.ini");
    const auto load = [&](const char *ini) {
        QFile f(file);
        REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(ini);
        f.close();
        return Settings::load(file).value();
    };
    Settings s = load("[rotator]\nhost=shack-pi.local\nport=4600\ninterval_s=2\nmin_angle_deg=2.5\n"
                      "elevation=true\n[rig]\nhost=::1\nport=4700\n");
    CHECK(s.rotator_host == u"shack-pi.local");
    CHECK(s.rotator_port == 4600);
    CHECK(s.rotator_interval_s == 2);
    CHECK(s.rotator_min_angle_deg == 2.5); // C locale, also under a decimal-comma locale
    CHECK(s.rotator_elevation);
    CHECK(s.rig_host == u"::1");
    CHECK(s.rig_port == 4700);

    s = load("[rotator]\nhost=\"a b\"\nport=0\ninterval_s=0\nmin_angle_deg=90\n[rig]\nhost=http://x/\n"
             "port=70000\n");
    CHECK(s.rotator_host == u"127.0.0.1");
    CHECK(s.rotator_port == 4533);
    CHECK(s.rotator_interval_s == 5);
    CHECK(s.rotator_min_angle_deg == 5.0);
    CHECK(s.rig_host == u"127.0.0.1");
    CHECK(s.rig_port == 4532);

    Settings custom;
    custom.rotator_host = QStringLiteral("192.0.2.7");
    custom.rotator_port = 4534;
    custom.rotator_interval_s = 10;
    custom.rotator_min_angle_deg = 0.5;
    custom.rotator_elevation = true;
    custom.rig_host = QStringLiteral("rig.example");
    custom.rig_port = 4535;
    REQUIRE(custom.save(file).has_value());
    CHECK(Settings::load(file).value() == custom);
}
