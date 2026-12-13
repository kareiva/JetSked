// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// The plane view worker (sorting, marks, coalescing) and the plane list model.
// Synthetic planes only (XX calls, 0x8xxxxx hex).

#include "jetsked/gui/plane_view.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDeadlineTimer>

using namespace jetsked;
using namespace jetsked::gui;
using Catch::Approx;
using std::chrono::seconds;

namespace {

PlaneInfo plane(const std::string &hex, double alt_m, double lat,
                std::chrono::system_clock::time_point at = {})
{
    PlaneInfo p;
    p.time = at;
    p.hex = hex;
    p.call = "XX" + hex.substr(2);
    p.position = {.lat_deg = lat, .lon_deg = 20.0};
    p.alt_m = alt_m;
    p.track_deg = 90.0;
    p.speed_mps = 0.0; // stays put when extrapolated
    p.type = "A320";
    return p;
}

appcore::ActivePlane scored(const PlaneInfo &p, int potential, double qrb_km)
{
    aircraft::NearestPlane n;
    n.plane = p;
    n.potential = potential;
    n.qrb_km = qrb_km;
    n.minutes = 4;
    return {
        .info = n, .path_index = 0, .look = appcore::PlaneLook::Simple, .selected = false, .alarm = false};
}

template <typename F> bool waitFor(F done)
{
    const QDeadlineTimer deadline(3'000);
    while (!done() && !deadline.hasExpired())
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    return done();
}

} // namespace

TEST_CASE("plane view: best first, marks in the same order", "[gui][planes]")
{
    std::vector<ShownPlane> in;
    const auto a = plane("800001", 3'000.0, 54.0);
    const auto b = plane("800002", 9'000.0, 54.1);
    const auto c = plane("800003", 6'000.0, 54.2);
    in.push_back({.plane = a, .score = scored(a, 50, 2.0).info, .heading_deg = 10.0});
    in.push_back({.plane = b, .score = scored(b, 100, 8.0).info, .heading_deg = 20.0});
    in.push_back({.plane = c, .score = scored(c, 100, 3.0).info, .heading_deg = 30.0});
    in.push_back({.plane = plane("800004", 1'000.0, 54.3), .score = std::nullopt, .heading_deg = 40.0});
    const PlaneView v = buildPlaneView(std::move(in));
    REQUIRE(v.planes.size() == 4);
    REQUIRE(v.marks.size() == 4);
    CHECK(v.planes[0].plane.hex == "800003"); // 100, nearer
    CHECK(v.planes[1].plane.hex == "800002"); // 100
    CHECK(v.planes[2].plane.hex == "800001"); // 50
    CHECK(v.planes[3].plane.hex == "800004"); // unscored
    CHECK(v.marks[0].heading_deg == Approx(30.0));
    CHECK(v.marks[0].label == u"XX0003 6000");
    CHECK(v.marks[0].halo == potentialColor(100));
    CHECK_FALSE(v.marks[3].halo.isValid());

    std::vector<ShownPlane> idle;
    idle.push_back({.plane = plane("800005", 1'000.0, 54.0), .score = std::nullopt, .heading_deg = 0.0});
    idle.push_back({.plane = plane("800006", 11'000.0, 54.0), .score = std::nullopt, .heading_deg = 0.0});
    const PlaneView by_alt = buildPlaneView(std::move(idle));
    CHECK(by_alt.planes.front().plane.hex == "800006"); // highest first
}

TEST_CASE("plane view worker: cache without a path, scored with one, coalesced", "[gui][planes]")
{
    const auto now = PlaneViewWorker::Clock::now();
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    // two reports, the plane moved north: heading 0 from them (not the track's 90)
    cache->insertOrUpdateIfNewer(plane("800001", 5'000.0, 54.0, now - seconds{20}));
    cache->insertOrUpdateIfNewer(plane("800001", 5'000.0, 54.1, now - seconds{10}));
    cache->insertOrUpdateIfNewer(plane("800002", 8'000.0, 55.0, now - seconds{10}));

    PlaneViewWorker worker(cache);
    int ready = 0;
    QObject::connect(&worker, &PlaneViewWorker::viewReady, [&ready] { ++ready; }); // direct: same thread
    const auto first = worker.updateOnce();
    REQUIRE(first);
    REQUIRE(first->planes.size() == 2);
    CHECK(first->planes[0].plane.hex == "800002"); // higher
    CHECK_FALSE(first->planes[0].score);
    CHECK(first->planes[1].heading_deg == Approx(0.0).margin(0.01));
    CHECK(first->planes[0].heading_deg == Approx(90.0)); // one report: the feed's track
    // without a path planes are grey and unlabelled (UX.md rule 18)
    REQUIRE(first->marks.size() == 2);
    for (const auto &m : first->marks) {
        CHECK(m.label.isEmpty());
        CHECK(m.color == idlePlaneColor());
        CHECK_FALSE(m.halo.isValid());
    }

    // a second view before the GUI took the first replaces it: one signal
    const auto second = worker.updateOnce();
    CHECK(ready == 1);
    CHECK(worker.take() == second);
    CHECK(worker.take() == nullptr);

    // a path is shown: the scored planes, rebuilt only for a new snapshot
    appcore::PlaneSnapshot s;
    s.paths.push_back({});
    s.planes.push_back(scored(cache->get("800001", now).value(), 75, 4.0));
    worker.setSnapshot(s);
    const auto with_path = worker.updateOnce();
    REQUIRE(with_path);
    REQUIRE(with_path->planes.size() == 1);
    CHECK(with_path->planes[0].score->potential == 75);
    CHECK(with_path->planes[0].heading_deg == Approx(0.0).margin(0.01));
    CHECK(worker.updateOnce() == nullptr);
    CHECK(ready == 2);

    // the path is gone: every plane again
    worker.setSnapshot(appcore::PlaneSnapshot{});
    const auto idle = worker.updateOnce();
    REQUIRE(idle);
    CHECK(idle->planes.size() == 2);
}

TEST_CASE("plane view worker runs on its own thread and stops", "[gui][planes]")
{
    const auto cache = std::make_shared<aircraft::PlaneCache>();
    cache->insertOrUpdateIfNewer(plane("800001", 5'000.0, 54.0, PlaneViewWorker::Clock::now()));
    PlaneViewWorker worker(cache, std::chrono::milliseconds{20});
    std::shared_ptr<const PlaneView> got;
    QObject::connect(&worker, &PlaneViewWorker::viewReady, &worker, [&] { got = worker.take(); });
    worker.start();
    REQUIRE(waitFor([&] { return got != nullptr; }));
    CHECK(got->planes.size() == 1);
    cache->clear(); // a feed switched off: gone at the next interval
    REQUIRE(waitFor([&] { return got && got->planes.empty(); }));
    worker.stop();
    CHECK_FALSE(worker.isRunning());
}

TEST_CASE("plane list model follows the view in place", "[gui][planes]")
{
    PlaneTableModel model;
    int inserted = 0;
    int removed = 0;
    int reset = 0;
    QObject::connect(&model, &QAbstractItemModel::rowsInserted, [&inserted] { ++inserted; });
    QObject::connect(&model, &QAbstractItemModel::rowsRemoved, [&removed] { ++removed; });
    QObject::connect(&model, &QAbstractItemModel::modelReset, [&reset] { ++reset; });

    std::vector<ShownPlane> in;
    const auto a = plane("800001", 3'000.4, 54.0);
    in.push_back({.plane = a, .score = scored(a, 100, 2.26).info, .heading_deg = 0.0});
    in.push_back({.plane = plane("800002", 9'000.0, 54.1), .score = std::nullopt, .heading_deg = 0.0});
    model.setView(std::make_shared<const PlaneView>(buildPlaneView(std::move(in))));
    REQUIRE(model.rowCount() == 2);
    CHECK(inserted == 1);
    CHECK(model.data(model.index(0, PlaneTableModel::Call)).toString() == u"XX0001");
    CHECK(model.data(model.index(0, PlaneTableModel::Alt)).toString() == u"3000");
    CHECK(model.data(model.index(0, PlaneTableModel::Potential)).toString() == u"100");
    CHECK(model.data(model.index(0, PlaneTableModel::Dist)).toString() == u"2.3");
    CHECK(model.data(model.index(0, PlaneTableModel::Minutes)).toString() == u"4");
    CHECK(model.data(model.index(0, PlaneTableModel::Potential), Qt::ForegroundRole).value<QColor>() ==
          potentialColor(100));
    CHECK(model.data(model.index(1, PlaneTableModel::Potential)).toString().isEmpty());
    CHECK(model.plane(1)->plane.hex == "800002");
    CHECK(model.plane(2) == nullptr);

    model.setView(nullptr);
    CHECK(model.rowCount() == 0);
    CHECK(removed == 1);
    CHECK(reset == 0); // never a reset: the selection and scroll position stay
}
