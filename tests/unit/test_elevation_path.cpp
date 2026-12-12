// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/geo.h"
#include "jetsked/elevation/elevation_path.h"
#include "jetsked/elevation/local_obstruction.h"
#include "jetsked/elevation/model.h"
#include "jetsked/elevation/tile.h"
#include "jetsked/elevation/tile_store.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <stop_token>
#include <vector>

using namespace jetsked::elevation;
using Catch::Approx;
using jetsked::geo::GeoPoint;
namespace geo = jetsked::geo;

namespace {

/// Linear test terrain: bilinear interpolation reproduces it exactly.
double terrain(double lat, double lon)
{
    return (1000.0 * (lat - 53.0)) + (500.0 * (lon - 24.0));
}

std::int16_t linear(double lat, double lon)
{
    return static_cast<std::int16_t>(std::lround(terrain(lat, lon)));
}

/// A Copernicus-style (pixel-is-point) 10 × 10 tile.
TileHeader copernicusHeader(int south, int west)
{
    TileHeader h;
    h.model = Model::Glo90;
    h.south = static_cast<std::int16_t>(south);
    h.west = static_cast<std::int16_t>(west);
    h.rows = 10;
    h.cols = 10;
    h.lat0 = south + 1.0;
    h.lon0 = west;
    h.dlat = 0.1;
    h.dlon = 0.1;
    return h;
}

void writeTile(const std::filesystem::path &dir, const TileHeader &h,
               const std::function<std::int16_t(double, double)> &f)
{
    std::vector<std::int16_t> s(static_cast<std::size_t>(h.rows) * h.cols);
    for (std::uint32_t r = 0; r < h.rows; ++r)
        for (std::uint32_t c = 0; c < h.cols; ++c)
            s[(static_cast<std::size_t>(r) * h.cols) + c] = f(h.lat0 - (r * h.dlat), h.lon0 + (c * h.dlon));
    auto blob = encodeTile(h, s);
    REQUIRE(blob);
    const std::filesystem::path p = dir / tileRelPath({.south = h.south, .west = h.west});
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary)
        .write(reinterpret_cast<const char *>(blob->data()),
               static_cast<std::streamsize>(blob->size())); // NOLINT
}

ElevationFn flat(double elevation_m)
{
    return [elevation_m](const GeoPoint &) { return ElevationSource::Sample{.elevation_m = elevation_m}; };
}

} // namespace

TEST_CASE("elevation path sample count truncates like upstream", "[elevation][path]")
{
    // Count = (int)(Distance · 1000 / StepWidth) + 1
    CHECK(elevationPathSampleCount(10.0, 90.0) == 112); // 111.1 → 111, + 1
    CHECK(elevationPathSampleCount(9.0, 90.0) == 101);  // an exact multiple includes the end point
    CHECK(elevationPathSampleCount(0.089, 90.0) == 1);
    CHECK(elevationPathSampleCount(0.0, 30.0) == 1);
    CHECK(elevationPathSampleCount(1.0, 0.0) == 0);
    CHECK(elevationPathSampleCount(1.0, -90.0) == 0);
    CHECK(elevationPathSampleCount(std::numeric_limits<double>::quiet_NaN(), 90.0) == 0);
    CHECK(elevationPathSampleCount(-1.0, 90.0) == 0);
}

TEST_CASE("elevation path over synthetic tiles", "[elevation][path]")
{
    const QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const std::filesystem::path dir = tmp.path().toStdString();
    for (int s = 53; s <= 55; ++s)
        for (int w = 24; w <= 26; ++w)
            writeTile(dir, copernicusHeader(s, w), linear);
    TileStore store(dir, Model::Glo90);
    const ElevationSource source({&store});

    const GeoPoint p1{.lat_deg = 54.2, .lon_deg = 24.3};
    const GeoPoint p2{.lat_deg = 55.7, .lon_deg = 26.6};
    const double step_m = model::defaultStepWidthM(Model::Glo90);
    const double dist_km = geo::distanceKm(p1, p2);

    SECTION("count, spacing, ends, bearing and values")
    {
        const auto ep = createElevationPath(p1, p2, step_m, elevationFn(source));
        REQUIRE(ep);
        CHECK(ep->valid);
        CHECK(ep->count() == static_cast<std::size_t>(dist_km * 1000.0 / step_m) + 1);
        CHECK(ep->distanceKm() == dist_km);
        CHECK(ep->bearing12Deg() == geo::bearingDeg(p1, p2));
        CHECK(ep->bearing21Deg() == geo::bearingDeg(p2, p1));

        // First sample at station 1, last within one step before station 2.
        CHECK(ep->sampleDistanceKm(0) == 0.0);
        CHECK(geo::distanceKm(ep->samplePoint(0), p1) < 1e-9);
        const double last_km = ep->sampleDistanceKm(ep->count() - 1);
        CHECK(last_km <= dist_km);
        CHECK(last_km > dist_km - (step_m / 1000.0));
        CHECK(geo::distanceKm(ep->samplePoint(ep->count() - 1), p2) ==
              Approx(dist_km - last_km).margin(1e-6));

        for (std::size_t i = 0; i < ep->count(); i += 97) {
            INFO("sample " << i);
            const GeoPoint p = ep->samplePoint(i);
            CHECK(ep->elevation_m[i] == Approx(terrain(p.lat_deg, p.lon_deg)).margin(1e-6));
            if (i + 1 < ep->count())
                CHECK(geo::distanceKm(p, ep->samplePoint(i + 1)) == Approx(step_m / 1000.0).epsilon(1e-9));
        }
    }
    SECTION("a published tile that is not downloaded invalidates the path")
    {
        std::set<TileKey> published;
        for (int s = 53; s <= 55; ++s)
            for (int w = 24; w <= 26; ++w)
                published.insert({.south = s, .west = w});
        published.insert({.south = 56, .west = 26}); // not on disk
        store.setPublishedTiles(published);
        const GeoPoint north{.lat_deg = 56.5, .lon_deg = 26.5};
        const auto ep = createElevationPath(p1, north, step_m, elevationFn(source));
        REQUIRE(ep);
        CHECK_FALSE(ep->valid);
        CHECK(ep->elevation_m.back() == 0.0); // missing values are 0, as upstream

        // Not published: open water, and the path stays valid.
        published.erase({.south = 56, .west = 26});
        store.setPublishedTiles(published);
        const auto wet = createElevationPath(p1, north, step_m, elevationFn(source));
        REQUIRE(wet);
        CHECK(wet->valid);
    }
    SECTION("a zero-length path has one sample")
    {
        const auto ep = createElevationPath(p1, p1, step_m, elevationFn(source));
        REQUIRE(ep);
        CHECK(ep->count() == 1);
        CHECK(ep->distanceKm() == 0.0);
        CHECK(ep->elevation_m[0] == Approx(terrain(p1.lat_deg, p1.lon_deg)).margin(1e-6));
        CHECK(ep->infoPoints().size() == 1); // upstream: index (int)NaN (deviation D18)
    }
    SECTION("from a bearing: the end point is computed, then the path between the points")
    {
        const auto ep = createElevationPathFromBearing(p1, 45.0, 50.0, step_m, elevationFn(source));
        REQUIRE(ep);
        const GeoPoint end = geo::destinationPoint(p1, 45.0, 50.0);
        CHECK(ep->p2.lat_deg == Approx(end.lat_deg).margin(1e-12));
        CHECK(ep->p2.lon_deg == Approx(end.lon_deg).margin(1e-12));
        CHECK(ep->count() == elevationPathSampleCount(geo::distanceKm(p1, ep->p2), step_m));
        CHECK(ep->bearing12Deg() == Approx(45.0).margin(1e-9));
    }
}

TEST_CASE("elevation path core is a pure function of an elevation callback", "[elevation][path]")
{
    const GeoPoint p1{.lat_deg = 50.0, .lon_deg = 10.0};
    const GeoPoint p2{.lat_deg = 50.0, .lon_deg = 11.0};
    std::vector<GeoPoint> asked;
    std::size_t n = 0;
    const ElevationFn profile = [&](const GeoPoint &p) {
        asked.push_back(p);
        return ElevationSource::Sample{.elevation_m = static_cast<double>(n++)};
    };
    const auto ep = createElevationPath(p1, p2, 1000.0, profile);
    REQUIRE(ep);
    REQUIRE(asked.size() == ep->count());
    CHECK(ep->count() == static_cast<std::size_t>(geo::distanceKm(p1, p2)) + 1);
    CHECK(asked.front() == p1);
    for (std::size_t i = 0; i < ep->count(); ++i)
        CHECK(ep->elevation_m[i] == static_cast<double>(i));

    SECTION("an incomplete sample anywhere invalidates the path")
    {
        std::size_t k = 0;
        const ElevationFn hole = [&](const GeoPoint &) {
            return ElevationSource::Sample{.elevation_m = 0.0, .complete = k++ != 30};
        };
        const auto bad = createElevationPath(p1, p2, 1000.0, hole);
        REQUIRE(bad);
        CHECK_FALSE(bad->valid);
    }
    SECTION("invalid input fails")
    {
        CHECK_FALSE(createElevationPath(p1, p2, 0.0, flat(0.0)));
        CHECK_FALSE(createElevationPath(p1, p2, std::numeric_limits<double>::quiet_NaN(), flat(0.0)));
        CHECK_FALSE(createElevationPath({.lat_deg = 91.0, .lon_deg = 0.0}, p2, 90.0, flat(0.0)));
        CHECK_FALSE(createElevationPath({.lat_deg = std::numeric_limits<double>::quiet_NaN(), .lon_deg = 0.0},
                                        p2, 90.0, flat(0.0)));
        CHECK_FALSE(createElevationPathFromBearing(p1, std::numeric_limits<double>::quiet_NaN(), 10.0, 90.0,
                                                   flat(0.0)));
    }
    SECTION("cancellation")
    {
        const std::stop_source stop;
        stop.request_stop();
        CHECK_FALSE(createElevationPath(p1, p2, 90.0, flat(0.0), stop.get_token()));
    }
}

TEST_CASE("deviation D17: paths across the antimeridian sample valid longitudes", "[elevation][path]")
{
    const GeoPoint p1{.lat_deg = 0.0, .lon_deg = 179.9};
    const GeoPoint p2{.lat_deg = 0.0, .lon_deg = -179.9};
    bool all_valid = true;
    const ElevationFn check = [&](const GeoPoint &p) {
        all_valid = all_valid && p.lon_deg >= -180.0 && p.lon_deg < 180.0;
        return ElevationSource::Sample{};
    };
    const auto ep = createElevationPath(p1, p2, 1000.0, check);
    REQUIRE(ep);
    CHECK(ep->count() == static_cast<std::size_t>(geo::distanceKm(p1, p2)) + 1);
    CHECK(ep->count() > 20);
    CHECK(all_valid);
    CHECK(ep->samplePoint(ep->count() - 1).lon_deg < 0.0);
}

TEST_CASE("deviation D18: info points stay inside the path", "[elevation][path]")
{
    // Find an equator path whose distance is a whole number of km: there
    // upstream's GetInfoPoints indexes Path[Count], one past the end.
    const GeoPoint p1{.lat_deg = 0.0, .lon_deg = 0.0};
    std::optional<GeoPoint> p2;
    for (int km = 5; km <= 60 && !p2; ++km) {
        double lon = km / geo::kEarthRadiusKm * 180.0 / std::numbers::pi;
        for (int k = 0; k < 8; ++k)
            lon = std::nextafter(lon, 0.0);
        for (int k = 0; k < 16 && !p2; ++k, lon = std::nextafter(lon, 1.0))
            if (geo::distanceKm(p1, {.lat_deg = 0.0, .lon_deg = lon}) == km)
                p2 = GeoPoint{.lat_deg = 0.0, .lon_deg = lon};
    }
    REQUIRE(p2);
    const auto whole_km = static_cast<std::size_t>(geo::distanceKm(p1, *p2));
    REQUIRE(geo::distanceKm(p1, *p2) == static_cast<double>(whole_km));

    std::size_t n = 0;
    const ElevationFn ramp = [&](const GeoPoint &) {
        return ElevationSource::Sample{.elevation_m = static_cast<double>(n++)};
    };
    const auto ep = createElevationPath(p1, *p2, 1000.0, ramp);
    REQUIRE(ep);
    REQUIRE(ep->count() == whole_km + 1);
    const auto info = ep->infoPoints();
    REQUIRE(info.size() == whole_km + 1);
    CHECK(info.front() == 0.0);
    CHECK(info.back() == static_cast<double>(whole_km)); // upstream: index Count, out of range
    ElevationPath wide = *ep;
    wide.step_width_m = 1500.0; // upstream throws above 1 km
    CHECK(wide.infoPoints().empty());
}

TEST_CASE("local obstruction", "[elevation][obstruction]")
{
    LocalObstruction o({.lat_deg = 54.0, .lon_deg = 25.0});
    CHECK(o.location().lat_deg == 54.0);

    SECTION("an empty entry is no obstruction (deviation D19)")
    {
        // Upstream: atan(-h/0) = -90°, atan(0/0) = NaN.
        CHECK_FALSE(o.epsilonRad(10.0, 123.0));
        CHECK_FALSE(o.epsilonRad(0.0, 123.0));
        // A height without a distance: upstream +90°, blocking every path.
        REQUIRE(o.set(123, 0.0, 30.0));
        CHECK_FALSE(o.epsilonRad(10.0, 123.4));
    }
    SECTION("atan((height - myheight) / distance) at the whole degree")
    {
        REQUIRE(o.set(10, 100.0, 20.0));
        CHECK(o.distanceM(10) == 100.0);
        CHECK(o.heightM(10) == 20.0);
        const double eps = std::atan(0.1);
        CHECK(*o.epsilonRad(10.0, 10.0) == Approx(eps));
        CHECK(*o.epsilonRad(10.0, 10.999) == Approx(eps));
        CHECK_FALSE(o.epsilonRad(10.0, 9.999));
        CHECK(*o.epsilonRad(30.0, 10.5) == Approx(-eps)); // below the antenna: negative, as upstream
    }
    SECTION("bearings are wrapped (deviation D19)")
    {
        REQUIRE(o.set(0, 50.0, 60.0));
        REQUIRE(o.set(10, 100.0, 20.0));
        CHECK(o.epsilonRad(10.0, 360.0) == o.epsilonRad(10.0, 0.0)); // upstream: index 360
        CHECK(o.epsilonRad(10.0, 370.5) == o.epsilonRad(10.0, 10.0));
        CHECK(o.epsilonRad(10.0, -350.0) == o.epsilonRad(10.0, 10.0));
        CHECK(o.epsilonRad(10.0, -1e-17) == o.epsilonRad(10.0, 0.0)); // rounds to 360.0
        CHECK_FALSE(o.epsilonRad(10.0, std::numeric_limits<double>::quiet_NaN()));
        CHECK_FALSE(o.epsilonRad(std::numeric_limits<double>::quiet_NaN(), 0.0));
        CHECK_FALSE(o.epsilonRad(10.0, std::numeric_limits<double>::infinity()));
    }
    SECTION("degrees out of range are rejected")
    {
        CHECK_FALSE(o.set(360, 1.0, 1.0));
        CHECK_FALSE(o.set(-1, 1.0, 1.0));
        CHECK(o.distanceM(360) == 0.0);
        CHECK(o.heightM(-1) == 0.0);
    }
}
