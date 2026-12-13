// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// PathController and PlaneController on flat terrain (no elevation data,
// no databases).

#include "jetsked/appcore/path_controller.h"
#include "jetsked/appcore/plane_controller.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/core/propagation_math.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>

#include <algorithm>

using namespace jetsked;
using namespace jetsked::appcore;
using Catch::Approx;
using std::chrono::seconds;

namespace {

constexpr std::chrono::system_clock::time_point kT0{seconds{1'800'000'000}};

net::NearestService::Config flat()
{
    net::NearestService::Config c;
    c.settings.best_case_elevation = false;
    return c;
}

PathRequest single(double max_alt_m = 12'200.0)
{
    PathRequest r;
    r.band = Band::B144M;
    r.mode = PathMode::Single;
    r.my = {.call = "XX1AA", .loc = "JO50VS"};
    r.dx = {.call = "XX2BB", .loc = "JO40"};
    r.planes_max_alt_m = max_alt_m;
    return r;
}

/// Run the event loop until \p done or 10 s.
template <typename F> bool waitFor(F done)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < 10'000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return done();
}

propagation::InfoPoint ip(double lon, double h1, double h2)
{
    return {
        .position = {.lat_deg = 50.0, .lon_deg = lon}, .dist_km = 0.0, .h1_m = h1, .h2_m = h2, .f1_m = 0.0};
}

PlaneInfo planeAt(const char *hex, const geo::GeoPoint &p, double alt_m, double track_deg,
                  PlaneCategory cat = PlaneCategory::Heavy)
{
    PlaneInfo pl;
    pl.time = kT0;
    pl.hex = hex;
    pl.call = std::string("XX") + hex;
    pl.position = p;
    pl.alt_m = alt_m;
    pl.track_deg = track_deg;
    pl.speed_mps = 220.0;
    pl.category = cat;
    return pl;
}

} // namespace

TEST_CASE("paths: visible stretches and hot spots (D51)", "[appcore][paths]")
{
    // visible, visible, too high, visible, ground (0 m: not drawn), too high
    const std::vector<propagation::InfoPoint> pts{ip(10.0, 10.0, 900.0),   ip(10.1, 200.0, 800.0),
                                                  ip(10.2, 5000.0, 700.0), ip(10.3, 600.0, 300.0),
                                                  ip(10.4, 0.0, 0.0),      ip(10.5, 100.0, 4000.0)};
    const auto v = visibleStretches(pts, 1000.0);
    REQUIRE(v.size() == 2);
    CHECK(v[0].size() == 2);
    CHECK(v[1].size() == 1);
    CHECK(v[1][0].lon_deg == 10.3);
    const auto hot = hotSpots(pts, 1000.0);
    REQUIRE(hot);
    CHECK(hot->first.lon_deg == 10.0);
    CHECK(hot->last.lon_deg == 10.4);
    CHECK_FALSE(hotSpots(std::span(pts).first(1), 1000.0));
}

TEST_CASE("paths: single mode", "[appcore][paths]")
{
    PathCalculator calc(flat());
    const auto set = calc.compute(single(1500.0));
    CHECK(set.errors.empty());
    REQUIRE(set.paths.size() == 1);
    const auto &v = set.paths.front();
    CHECK(v.result.dx.site.location.call == "XX2BB");
    REQUIRE_FALSE(v.info_points.empty());
    CHECK(v.min_h_m.size() == v.info_points.size());
    CHECK(v.route.size() == v.info_points.size());
    // GetMinH: max(H1, H2), at most the maximum altitude
    for (std::size_t i = 0; i < v.info_points.size(); ++i)
        CHECK(v.min_h_m[i] == std::min(std::max(v.info_points[i].h1_m, v.info_points[i].h2_m), 1500.0));
    CHECK(v.min_h_m.front() == 1500.0); // station 2 cannot see low over station 1
    // on flat ground the usable part is one stretch in the middle
    CHECK(v.visible.size() == 1);
    CHECK(v.hot);
    CHECK(v.distance_km == Approx(geo::distanceKm(maidenhead::toLatLon("JO50VS").value(),
                                                  maidenhead::toLatLon("JO40").value())));
    // chart: flat terrain, LOS from antenna to antenna
    CHECK_FALSE(v.terrain_m.empty());
    CHECK(std::ranges::all_of(v.terrain_m, [](double e) { return e == 0.0; }));
    REQUIRE(v.los_m.size() == v.terrain_m.size());
    CHECK(v.los_m.front() == Approx(10.0));
    // bounds: both stations
    CHECK(set.bounds.max_lon_deg == Approx(v.result.my.site.location.position.lon_deg));
    CHECK(set.bounds.min_lon_deg == Approx(v.result.dx.site.location.position.lon_deg));
}

TEST_CASE("paths: multi mode skips invalid stations", "[appcore][paths]")
{
    PathCalculator calc(flat());
    PathRequest r = single();
    r.mode = PathMode::Multi;
    r.watch = {
        {.call = "XX2BB", .loc = "JO40"}, {.call = "X", .loc = "JN59"}, {.call = "XX3CC", .loc = "JO62"}};
    const auto set = calc.compute(r);
    CHECK(set.paths.size() == 2);
    CHECK(set.errors.size() == 1);
    CHECK(set.paths[0].terrain_m.empty()); // no chart in multi mode
    CHECK(set.bounds.max_lat_deg == Approx(maidenhead::toLatLon("JO62").value().lat_deg));
}

TEST_CASE("paths: a stop request cancels", "[appcore][paths]")
{
    PathCalculator calc(flat());
    const std::stop_source s;
    s.request_stop();
    const auto set = calc.compute(single(), s.get_token());
    CHECK(set.paths.empty());
    CHECK_FALSE(set.errors.empty());
}

TEST_CASE("paths: the controller answers on its worker thread", "[appcore][paths]")
{
    PathController c(flat());
    std::vector<PathSet> got;
    const QObject context;
    QObject::connect(&c, &PathController::pathsReady, &context, [&](const PathSet &s) { got.push_back(s); });
    (void)c.request(single());
    const auto gen = c.request(single(500.0));
    REQUIRE(waitFor([&] { return !got.empty() && got.back().generation == gen; }));
    CHECK(got.back().paths.size() == 1);
    c.stop();
}

TEST_CASE("planes: scoring, filter, selection and chart", "[appcore][planes]")
{
    PathCalculator calc(flat());
    const auto set = calc.compute(single());
    const auto paths = shownPaths(set);
    REQUIRE(paths.size() == 1);
    const auto &path = paths.front().path;
    const geo::GeoPoint mid = path.midPoint();
    const double cross = std::fmod(path.bearing12Deg() + 90.0, 360.0);

    const std::vector<PlaneInfo> planes{
        planeAt("000001", mid, 11'000.0, cross),                                    // on the path, high: 100
        planeAt("000002", mid, 11'000.0, cross, PlaneCategory::Light),              // filtered by category
        planeAt("000003", geo::destinationPoint(mid, 0.0, 2'000.0), 11'000.0, 0.0), // far outside
    };
    PlaneOptions o;
    o.filter.min_category = PlaneCategory::Medium;
    o.alarm = {.enabled = true, .distance_km = 50.0};
    const auto s = evaluatePlanes(kT0, paths, planes, o, {"000001"});
    CHECK(s.filter_active);
    REQUIRE(s.planes.size() == 1);
    const auto &a = s.planes.front();
    CHECK(a.info.plane.hex == "000001");
    CHECK(a.info.potential == 100);
    CHECK(a.look == PlaneLook::Detailed);
    CHECK(a.selected);
    CHECK(a.alarm);
    CHECK(s.tracked == std::optional<std::string>("000001"));
    REQUIRE(s.paths.size() == 1);
    CHECK(s.paths[0].dx_call == "XX2BB");
    CHECK(s.paths[0].highest_potential == 100);
    REQUIRE(s.paths[0].nearest);
    REQUIRE(s.chart.size() == 1);
    // the crossing lies on the path within a km of its mid point
    CHECK(s.chart[0].dist_km == Approx(path.distanceKm() / 2.0).margin(1.5));
    CHECK(s.chart[0].above_min_h);

    // nothing selected: tracking stops
    CHECK_FALSE(evaluatePlanes(kT0, paths, planes, o, {}).tracked);

    // alarms fire once per plane, and not at all when disabled
    AlarmMonitor m;
    CHECK(m.update(s, o.alarm).size() == 1);
    CHECK(m.update(s, o.alarm).empty());
    CHECK(m.active());
    CHECK(m.update(s, {.enabled = false, .distance_km = 50.0}).empty());
    CHECK_FALSE(m.active());
    CHECK(m.update(s, o.alarm).size() == 1);
}

TEST_CASE("planes: a plane keeps its best path", "[appcore][planes]")
{
    PathCalculator calc(flat());
    PathRequest r = single();
    r.mode = PathMode::Multi;
    r.watch = {{.call = "XX2BB", .loc = "JO40"}, {.call = "XX3CC", .loc = "JO62"}};
    const auto paths = shownPaths(calc.compute(r));
    REQUIRE(paths.size() == 2);
    // on the second path's mid point, crossing it
    const auto &p2 = paths[1].path;
    const std::vector<PlaneInfo> planes{
        planeAt("000001", p2.midPoint(), 11'000.0, std::fmod(p2.bearing12Deg() + 90.0, 360.0))};
    const auto s = evaluatePlanes(kT0, paths, planes, {}, {});
    REQUIRE(s.planes.size() == 1);
    CHECK(s.planes[0].path_index == 1);
    CHECK(s.paths[1].highest_potential == 100);
    CHECK(s.chart.empty()); // no chart in multi mode
}

TEST_CASE("planes: the controller takes snapshots of the cache", "[appcore][planes]")
{
    PathCalculator calc(flat());
    const auto paths = shownPaths(calc.compute(single()));
    const auto &path = paths.front().path;
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    (void)cache->insertOrUpdateIfNewer(
        planeAt("000001", path.midPoint(), 11'000.0, std::fmod(path.bearing12Deg() + 90.0, 360.0)));

    PlaneOptions o;
    o.alarm = {.enabled = true, .distance_km = 50.0};
    o.interval = std::chrono::milliseconds(50);
    PlaneController c(cache, o);
    c.setClock([] { return kT0; });
    c.setPaths(paths);
    c.setSelected("000001", true);

    const auto once = c.updateOnce();
    REQUIRE(once.planes.size() == 1);
    CHECK(once.tracked == std::optional<std::string>("000001"));

    std::vector<PlaneSnapshot> snaps;
    std::vector<AlarmEvent> alarms;
    const QObject context;
    QObject::connect(&c, &PlaneController::planesUpdated, &context,
                     [&](const PlaneSnapshot &s) { snaps.push_back(s); });
    QObject::connect(&c, &PlaneController::alarmRaised, &context,
                     [&](const AlarmEvent &e) { alarms.push_back(e); });
    c.setPaths(paths); // clears the selection
    c.start();
    REQUIRE(waitFor([&] { return snaps.size() >= 2; }));
    c.stop();
    CHECK(snaps.back().planes.size() == 1);
    CHECK_FALSE(snaps.back().tracked);
    CHECK(alarms.empty()); // already raised by updateOnce()
}
