// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/appcore/dx_history.h"
#include "jetsked/core/settings.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>

using namespace jetsked;
using appcore::DxHistory;

namespace {
QDateTime at(int minute)
{
    return {QDate(2026, 12, 13), QTime(10, minute), QTimeZone::UTC};
}
} // namespace

TEST_CASE("DX history puts new stations on top", "[appcore][dx_history]")
{
    DxHistory h;
    CHECK(h.record(QStringLiteral("xx1aa"), QStringLiteral("jo62QM"), QStringLiteral("B144M"), at(0)));
    CHECK(h.record(QStringLiteral("XX2BB"), QStringLiteral("KO24pq"), QStringLiteral("B432M"), at(1)));
    REQUIRE(h.entries().size() == 2);
    CHECK(h.entries()[0].call == u"XX2BB");
    CHECK(h.entries()[1] == DxHistoryEntry{.call = QStringLiteral("XX1AA"),
                                           .loc = QStringLiteral("JO62qm"),
                                           .band = QStringLiteral("B144M"),
                                           .time_utc = at(0)});
}

TEST_CASE("DX history moves a repeated station up instead of repeating it", "[appcore][dx_history]")
{
    DxHistory h;
    h.record(QStringLiteral("XX1AA"), QStringLiteral("JO62qm"), QStringLiteral("B144M"), at(0));
    h.record(QStringLiteral("XX2BB"), QStringLiteral("KO24pq"), QStringLiteral("B144M"), at(1));
    h.record(QStringLiteral("XX1AA"), QStringLiteral("jo62qm"), QStringLiteral("B432M"), at(2));
    REQUIRE(h.entries().size() == 2);
    CHECK(h.entries()[0].call == u"XX1AA");
    CHECK(h.entries()[0].band == u"B432M");
    CHECK(h.entries()[0].time_utc == at(2));
    // another locator of the same call is another entry
    h.record(QStringLiteral("XX1AA"), QStringLiteral("JO62"), QStringLiteral("B144M"), at(3));
    CHECK(h.entries().size() == 3);
}

TEST_CASE("DX history rejects invalid input and keeps its maximum", "[appcore][dx_history]")
{
    DxHistory h({}, 3);
    CHECK_FALSE(h.record(QString(), QStringLiteral("JO62qm"), QStringLiteral("B144M"), at(0)));
    CHECK_FALSE(
        h.record(QStringLiteral("not a call"), QStringLiteral("JO62qm"), QStringLiteral("B144M"), at(0)));
    CHECK_FALSE(h.record(QStringLiteral("XX1AA"), QStringLiteral("ZZ99"), QStringLiteral("B144M"), at(0)));
    CHECK_FALSE(h.record(QStringLiteral("XX1AA"), QStringLiteral("JO62qm"), QStringLiteral("B145M"), at(0)));
    CHECK_FALSE(h.record(QStringLiteral("XX1AA"), QStringLiteral("JO62qm"), QStringLiteral("B144M"), {}));
    CHECK(h.entries().empty());

    for (int i = 0; i < 5; ++i)
        h.record(QStringLiteral("XX%1AA").arg(i), QStringLiteral("JO62qm"), QStringLiteral("B144M"), at(i));
    REQUIRE(h.entries().size() == 3);
    CHECK(h.entries()[0].call == u"XX4AA");
    CHECK(h.entries()[2].call == u"XX2AA");

    CHECK(h.indexOf(QStringLiteral("xx3aa"), QStringLiteral("jo62QM")) == 1U);
    CHECK_FALSE(h.indexOf(QStringLiteral("XX0AA"), QStringLiteral("JO62qm")));
    CHECK(h.remove(1));
    CHECK_FALSE(h.remove(5));
    REQUIRE(h.entries().size() == 2);
    CHECK(h.entries()[1].call == u"XX2AA");
}

TEST_CASE("DX history times are stored as UTC", "[appcore][dx_history]")
{
    DxHistory h;
    const QDateTime local(QDate(2026, 12, 13), QTime(12, 0), QTimeZone::fromSecondsAheadOfUtc(7200));
    h.record(QStringLiteral("XX1AA"), QStringLiteral("JO62qm"), QStringLiteral("B144M"), local);
    CHECK(h.entries()[0].time_utc.timeSpec() == Qt::UTC);
    CHECK(h.entries()[0].time_utc == at(0));
}

TEST_CASE("DX history distance from my locator", "[appcore][dx_history]")
{
    const DxHistoryEntry e{.call = QStringLiteral("XX1AA"),
                           .loc = QStringLiteral("JO62qm"),
                           .band = QStringLiteral("B144M"),
                           .time_utc = at(0)};
    CHECK_FALSE(DxHistory::distanceKm(QString(), e));
    const auto d = DxHistory::distanceKm(QStringLiteral("JO62qm"), e);
    REQUIRE(d);
    CHECK(*d == Catch::Approx(0.0).margin(1e-9));
    const auto far = DxHistory::distanceKm(QStringLiteral("KO24pq"), e);
    REQUIRE(far);
    CHECK(*far > 500.0);
    CHECK(*far < 1500.0);
}

TEST_CASE("DX history round-trips through the settings file", "[appcore][dx_history][settings]")
{
    const QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("jetsked.ini"));
    DxHistory h;
    h.record(QStringLiteral("XX1AA"), QStringLiteral("JO62qm"), QStringLiteral("B144M"), at(0));
    h.record(QStringLiteral("XX2BB"), QStringLiteral("KO24pq"), QStringLiteral("B1_2G"), at(1));
    Settings s;
    s.dx_call = QStringLiteral("XX2BB");
    s.dx_loc = QStringLiteral("KO24pq");
    s.dx_history = h.entries();
    REQUIRE(s.save(file));
    {
        const QSettings ini(file, QSettings::IniFormat);
        CHECK(ini.value(QStringLiteral("history/dx/1/time")).toString() == u"2026-12-13T10:01:00Z");
    }
    const auto back = Settings::load(file);
    REQUIRE(back);
    CHECK(back->dx_history == s.dx_history);
    CHECK(back->dx_call == u"XX2BB");
    CHECK(back->dx_loc == u"KO24pq");

    // an empty history removes the old entries
    Settings empty = *back;
    empty.dx_history.clear();
    REQUIRE(empty.save(file));
    CHECK(Settings::load(file)->dx_history.empty());
}

TEST_CASE("invalid DX history entries are dropped on load", "[appcore][dx_history][settings]")
{
    const QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("jetsked.ini"));
    {
        QFile f(file);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(
            "[history]\n"
            "dx\\size=6\n"
            "dx\\1\\call=XX1AA\ndx\\1\\loc=JO62qm\ndx\\1\\band=B144M\ndx\\1\\time=2026-12-13T10:00:00Z\n"
            "dx\\2\\call=not a call\ndx\\2\\loc=JO62qm\ndx\\2\\band=B144M\ndx\\2\\time=2026-12-13T10:00:00Z\n"
            "dx\\3\\call=XX2BB\ndx\\3\\loc=ZZ99\ndx\\3\\band=B144M\ndx\\3\\time=2026-12-13T10:00:00Z\n"
            "dx\\4\\call=XX3CC\ndx\\4\\loc=KO24\ndx\\4\\band=B144M\ndx\\4\\time=13.12.2026 10:00\n"
            "dx\\5\\call=XX4DD\ndx\\5\\loc=KO24\ndx\\5\\band=B145M\ndx\\5\\time=2026-12-13T10:00:00Z\n"
            "dx\\6\\call=xx1aa\ndx\\6\\loc=jo62qm\ndx\\6\\band=B432M\ndx\\6\\time=2026-12-13T09:00:00Z\n");
    }
    const auto s = Settings::load(file);
    REQUIRE(s);
    REQUIRE(s->dx_history.size() == 1);
    CHECK(s->dx_history[0] == DxHistoryEntry{.call = QStringLiteral("XX1AA"),
                                             .loc = QStringLiteral("JO62qm"),
                                             .band = QStringLiteral("B144M"),
                                             .time_utc = at(0)});
}
