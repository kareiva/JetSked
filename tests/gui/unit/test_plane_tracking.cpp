// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Selecting and tracking a plane: the plane list, the map's ring and the
// tracker stay in step. Synthetic planes only (XX calls, 0x8xxxxx hex).

#include "jetsked/gui/plane_tracking.h"

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QTableView>
#include <QWidget>

#include <algorithm>
#include <memory>
#include <ranges>
#include <vector>

using namespace jetsked;
using namespace jetsked::gui;
using Clock = std::chrono::system_clock;

namespace {

constexpr Clock::time_point kT0{std::chrono::hours(500'000)};

PlaneInfo plane(const std::string &hex, double alt_m, double lat)
{
    PlaneInfo p;
    p.time = kT0;
    p.hex = hex;
    p.call = "XX" + hex.substr(2);
    p.position = {.lat_deg = lat, .lon_deg = 20.0};
    p.alt_m = alt_m;
    p.speed_mps = 0.0;
    return p;
}

/// A plane list, a map layer and the controller over one cache, as in the main window.
struct Fixture {
    std::shared_ptr<aircraft::PlaneCache> cache = std::make_shared<aircraft::PlaneCache>();
    QWidget map;
    QTableView table;
    PlaneTableModel model;
    std::shared_ptr<PlaneLayer> layer = std::make_shared<PlaneLayer>();
    std::unique_ptr<PlaneTrackingController> tracker_owner;
    PlaneTrackingController &tracking;
    // trackingChanged and lost, recorded
    std::vector<bool> changed;
    std::vector<QString> lost;

    Fixture() : tracking(makeController())
    {
        QObject::connect(&tracking, &PlaneTrackingController::trackingChanged,
                         [this](bool on) { changed.push_back(on); });
        QObject::connect(&tracking, &PlaneTrackingController::lost,
                         [this](const QString &name) { lost.push_back(name); });
        tracking.setClock([] { return kT0 + std::chrono::seconds(1); });
        // highest first: 800003, 800002, 800001
        for (const auto &p :
             {plane("800001", 3'000.0, 54.0), plane("800002", 6'000.0, 54.1), plane("800003", 9'000.0, 54.2)})
            cache->insertOrUpdateIfNewer(p);
        showCache();
        table.resize(400, 300);
        table.show();
        QApplication::processEvents();
    }
    ~Fixture() = default;
    Fixture(const Fixture &) = delete;
    Fixture(Fixture &&) = delete;
    Fixture &operator=(Fixture &&) = delete;

    PlaneTrackingController &makeController()
    {
        // the controller connects to the table's selection model: set the model first
        table.setModel(&model);
        tracker_owner = std::make_unique<PlaneTrackingController>(cache, &table, &model, layer, &map);
        return *tracker_owner;
    }
    Fixture &operator=(const Fixture &) = delete;

    /// What PlaneViewWorker and MainWindow::showPlaneView do with the cache.
    void showCache()
    {
        std::vector<ShownPlane> planes;
        for (auto &p : cache->getAll(kT0 + std::chrono::seconds(1)))
            planes.push_back({.plane = std::move(p), .score = std::nullopt, .heading_deg = 0.0});
        show(std::make_shared<const PlaneView>(buildPlaneView(std::move(planes))));
    }
    void show(std::shared_ptr<const PlaneView> view) { tracking.showView(std::move(view)); }

    [[nodiscard]] int rowOf(const std::string &hex) const
    {
        const auto &planes = model.view()->planes;
        const auto it = std::ranges::find(planes, hex, [](const ShownPlane &sp) { return sp.plane.hex; });
        return it == planes.end() ? -1 : static_cast<int>(it - planes.begin());
    }
    [[nodiscard]] int selectedRow() const
    {
        const auto rows = table.selectionModel()->selectedRows();
        return rows.size() == 1 ? rows.front().row() : -1;
    }
    void clickRow(int row)
    {
        const QPoint at = table.visualRect(model.index(row, 0)).center();
        QWidget *vp = table.viewport();
        QMouseEvent press(QEvent::MouseButtonPress, at, vp->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(vp, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, at, vp->mapToGlobal(at), Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        QApplication::sendEvent(vp, &release);
        QApplication::processEvents();
    }
};

} // namespace

TEST_CASE("plane tracking: clicking a list row tracks the plane and rings it on the map", "[gui][track]")
{
    Fixture f;
    const int row = f.rowOf("800002");
    REQUIRE(row == 1);
    f.clickRow(row);
    CHECK(f.tracking.tracker().isTracking());
    CHECK(f.tracking.tracker().hex() == "800002");
    CHECK(f.selectedRow() == row);
    CHECK(f.layer->selected() == std::optional<std::size_t>(row));
    CHECK(f.changed == std::vector{true});

    // another row tracks the other plane
    f.clickRow(f.rowOf("800001"));
    CHECK(f.tracking.tracker().hex() == "800001");
    CHECK(f.layer->selected() == std::optional<std::size_t>(f.rowOf("800001")));

    // a click on the tracked row stops tracking
    f.clickRow(f.rowOf("800001"));
    CHECK_FALSE(f.tracking.tracker().isTracking());
    CHECK(f.selectedRow() == -1);
    CHECK_FALSE(f.layer->selected());
}

TEST_CASE("plane tracking: keyboard and double click in the list", "[gui][track]")
{
    Fixture f;
    f.clickRow(0);
    REQUIRE(f.tracking.tracker().hex() == f.model.view()->planes[0].plane.hex);
    // arrow down: the next plane is tracked
    f.table.setFocus();
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(&f.table, &down);
    CHECK(f.tracking.tracker().hex() == f.model.view()->planes[1].plane.hex);
    CHECK(f.layer->selected() == std::optional<std::size_t>(1));

    // a double click on another row (centres the map in the app) tracks it and keeps it
    const QPoint at = f.table.visualRect(f.model.index(2, 0)).center();
    QWidget *vp = f.table.viewport();
    const auto send = [&](QEvent::Type type, Qt::MouseButtons buttons) {
        QMouseEvent e(type, at, vp->mapToGlobal(at), Qt::LeftButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(vp, &e);
    };
    send(QEvent::MouseButtonPress, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, Qt::NoButton);
    send(QEvent::MouseButtonDblClick, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, Qt::NoButton);
    CHECK(f.tracking.tracker().hex() == f.model.view()->planes[2].plane.hex);
    CHECK(f.selectedRow() == 2);
}

TEST_CASE("plane tracking: a plane picked on the map is selected in the list", "[gui][track]")
{
    Fixture f;
    // the map's click on a plane
    CHECK(f.tracking.toggle("800001"));
    CHECK(f.tracking.tracker().hex() == "800001");
    CHECK(f.selectedRow() == f.rowOf("800001"));
    CHECK(f.layer->selected() == std::optional<std::size_t>(f.rowOf("800001")));

    // the list is rebuilt in a new order: the selection follows the plane
    f.cache->insertOrUpdateIfNewer([] {
        auto p = plane("800001", 12'000.0, 54.0);
        p.time = kT0 + std::chrono::seconds(1);
        return p;
    }());
    f.showCache();
    REQUIRE(f.rowOf("800001") == 0);
    CHECK(f.selectedRow() == 0);
    CHECK(f.layer->selected() == std::optional<std::size_t>(0));
    // the readout follows the new report after update()
    f.tracking.update();
    REQUIRE(f.tracking.tracker().current());
    CHECK(f.tracking.tracker().current()->plane.alt_m == 12'000.0);

    // a second click on it on the map stops tracking
    CHECK_FALSE(f.tracking.toggle("800001"));
    CHECK_FALSE(f.tracking.tracker().isTracking());
    CHECK(f.selectedRow() == -1);
    CHECK_FALSE(f.layer->selected());

    // a plane the feeds do not have is not tracked
    CHECK_FALSE(f.tracking.toggle("8FFFFF"));
    CHECK(f.selectedRow() == -1);
}

TEST_CASE("plane tracking: stop", "[gui][track]")
{
    Fixture f;
    REQUIRE(f.tracking.track("800003"));
    f.tracking.stop();
    CHECK_FALSE(f.tracking.tracker().isTracking());
    CHECK(f.selectedRow() == -1);
    CHECK_FALSE(f.layer->selected());
    CHECK(f.changed == std::vector{true, false});
    // stopping again changes nothing
    f.tracking.stop();
    CHECK(f.changed.size() == 2);
}

TEST_CASE("plane tracking: the tracked plane disappears from the feeds", "[gui][track]")
{
    Fixture f;
    f.clickRow(f.rowOf("800002"));
    REQUIRE(f.tracking.tracker().isTracking());

    // still shown in the list, but the cache dropped it: lost at the next update
    f.cache->remove("800002");
    f.tracking.update();
    CHECK(f.tracking.tracker().state() == aircraft::PlaneTracker::State::Lost);
    CHECK(f.lost == std::vector{QStringLiteral("XX0002")});
    CHECK(f.changed == std::vector{true, false});
    CHECK(f.selectedRow() == -1);
    CHECK_FALSE(f.layer->selected());

    // the next view no longer has it; nothing is selected and nothing breaks
    f.showCache();
    CHECK(f.rowOf("800002") == -1);
    CHECK(f.selectedRow() == -1);
    f.tracking.update();
    CHECK(f.lost.size() == 1);
}

TEST_CASE("plane tracking: a tracked plane outside the view keeps tracking", "[gui][track]")
{
    Fixture f;
    REQUIRE(f.tracking.track("800002"));
    // e.g. a new path: the view shows only other planes
    std::vector<ShownPlane> others;
    others.push_back({.plane = plane("800003", 9'000.0, 54.2), .score = std::nullopt, .heading_deg = 0.0});
    f.show(std::make_shared<const PlaneView>(buildPlaneView(std::move(others))));
    CHECK(f.tracking.tracker().isTracking());
    CHECK(f.selectedRow() == -1);
    CHECK_FALSE(f.layer->selected());
    // back in view: selected again
    f.showCache();
    CHECK(f.selectedRow() == f.rowOf("800002"));
}

TEST_CASE("plane tracking: the read-out uses the C locale", "[gui][track]")
{
    const QLocale before;
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    aircraft::TrackedPlane t{.plane = plane("800004", 9'000.0, 54.0), .look = std::nullopt, .at = kT0};
    CHECK(trackReadout(t).startsWith(u"XX0004"));
    t.look = track::Look{
        .azimuth_deg = 123.46, .elevation_deg = -0.66, .distance_km = 245.26, .slant_range_km = 246.0};
    CHECK(trackReadout(t) == u"XX0004  az 123.5°  el -0.7°  245.3 km");
    t.plane.call.clear();
    CHECK(trackName(t.plane) == u"800004");
    QLocale::setDefault(before);
}
