// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/elevation_chart.h"
#include "jetsked/propagation/path_builder.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QAreaSeries>
#include <QCoreApplication>
#include <QLineSeries>
#include <QScatterSeries>
#include <QValueAxis>

#include <algorithm>
#include <array>

using namespace jetsked;
using Catch::Approx;

namespace {

/// About 66 km along the 54th parallel, flat 100 m with a 600 m hill at 30 km.
elevation::ElevationPath terrain()
{
    elevation::ElevationPath e;
    e.p1 = {.lat_deg = 54.0, .lon_deg = 25.0};
    e.p2 = {.lat_deg = 54.0, .lon_deg = 26.0};
    e.step_width_m = 1000.0;
    const auto n = elevation::elevationPathSampleCount(e.distanceKm(), e.step_width_m);
    e.elevation_m.assign(n, 100.0);
    e.elevation_m[30] = 600.0;
    return e;
}

propagation::PropagationPath path(const elevation::ElevationPath &e)
{
    const propagation::PathRequest request{
        .ends = {.p1 = e.p1, .h1_m = 110.0, .p2 = e.p2, .h2_m = 120.0},
        .settings = {.qrg_ghz = 0.144, .radius_km = 6371.0 * 1.5, .f1_clearance = 0.6, .step_m = 1000.0},
        .near_field_m = 0.0,
        .local_obstruction_rad = std::nullopt};
    auto p = propagation::createPropagationPath(request, e);
    REQUIRE(p);
    return *p;
}

} // namespace

TEST_CASE("path profile data", "[gui][chart]")
{
    const auto e = terrain();
    const auto p = path(e);
    constexpr double kMaxAlt = 12200.0;
    const gui::PathProfile prof = gui::makePathProfile(e, p, kMaxAlt);

    CHECK(prof.distance_km == Approx(p.distanceKm()));
    CHECK(prof.terrain.size() == static_cast<qsizetype>(e.infoPoints().size()));
    CHECK(prof.terrain[30].y() == 600.0);
    CHECK(prof.f1_clearance.size() == prof.terrain.size());
    // the clearance is zero at the stations and above the terrain between them
    CHECK(prof.f1_clearance.front().y() == Approx(prof.terrain.front().y()));
    CHECK(prof.f1_clearance[30].y() > 600.0);

    REQUIRE(prof.min_h1.size() == prof.min_h2.size());
    REQUIRE(prof.min_h.size() == prof.min_h1.size());
    REQUIRE(prof.line_of_sight.size() == prof.min_h1.size());
    CHECK(prof.min_h1.front().y() == Approx(110.0));
    CHECK(prof.min_h2.back().y() == Approx(120.0));
    CHECK(prof.min_h.back().x() == Approx(p.distanceKm()));
    for (qsizetype i = 0; i < prof.min_h.size(); ++i) {
        const double expected = std::min(std::max(prof.min_h1[i].y(), prof.min_h2[i].y()), kMaxAlt);
        CHECK(prof.min_h[i].y() == Approx(expected));
    }
    // the line of sight runs from antenna to antenna
    CHECK(prof.line_of_sight.front().y() == Approx(110.0));
    CHECK(prof.line_of_sight.back().y() == Approx(120.0).margin(1e-6));
}

TEST_CASE("elevation chart shows the profile and planes", "[gui][chart]")
{
    const auto e = terrain();
    const gui::PathProfile prof = gui::makePathProfile(e, path(e), 12000.0);
    gui::ElevationChart chart;
    chart.setProfile(prof);
    chart.setStationLabels(QStringLiteral("XX0AAA"), QStringLiteral("XX9ZZZ"));

    CHECK(chart.terrainSeries()->upperSeries()->points() == prof.terrain);
    CHECK(chart.minH1Series()->points() == prof.min_h1);
    CHECK(chart.commonZoneSeries()->lowerSeries()->points() == prof.min_h);
    CHECK(chart.maxAltSeries()->count() == prof.min_h.size());
    CHECK(chart.maxAltSeries()->at(0).y() == 12000.0);
    CHECK(chart.axisX()->max() == Approx(prof.distance_km));
    CHECK(chart.axisY()->max() >= 12000.0);

    CHECK(chart.minH1Series()->isVisible());
    CHECK_FALSE(chart.lineOfSightSeries()->isVisible());
    chart.setView(gui::ElevationChart::View::Terrain);
    CHECK_FALSE(chart.minH1Series()->isVisible());
    CHECK(chart.lineOfSightSeries()->isVisible());
    CHECK(chart.f1Series()->isVisible());
    CHECK(chart.axisY()->max() < 2000.0); // zoomed to the terrain

    const std::array planes{
        gui::PlaneMarker{
            .label = QStringLiteral("XXA1"), .dist_km = 20.0, .alt_m = 11000.0, .above_min_h = true},
        gui::PlaneMarker{
            .label = QStringLiteral("XXA2"), .dist_km = 40.0, .alt_m = 900.0, .above_min_h = false},
    };
    chart.setPlanes(planes);
    REQUIRE(chart.planesHighSeries()->count() == 1);
    CHECK(chart.planesHighSeries()->at(0) == QPointF(20.0, 11000.0));
    REQUIRE(chart.planesLowSeries()->count() == 1);

    chart.clear();
    CHECK(chart.terrainSeries()->upperSeries()->count() == 0);
    CHECK(chart.planesHighSeries()->count() == 0);
}

TEST_CASE("the chart's size hint does not follow its own size", "[gui][chart]")
{
    // QGraphicsView's size hint is the scene plus the frame, and the chart's
    // scene follows the view: inside a dock (which follows size hints until
    // the user drags it) that made the chart grow by itself after start-up
    gui::ElevationChart chart;
    gui::PathProfile prof;
    prof.distance_km = 400.0;
    prof.max_alt_m = 12'000.0;
    for (int km = 0; km <= 400; km += 10)
        prof.terrain.append(QPointF(km, 100.0 + km % 50));
    chart.setProfile(prof);
    const QSize hint = chart.sizeHint();
    for (const QSize s : {QSize(700, 220), QSize(900, 400), QSize(1200, 700)}) {
        chart.resize(s);
        chart.show();
        QCoreApplication::processEvents();
        CHECK(chart.sizeHint() == hint);
    }
    CHECK(hint.height() <= 300);
}
