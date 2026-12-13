// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// What the map and the plane list show, built off the GUI thread.
//
// PlaneViewWorker takes the planes (scored by PlaneController while a path is
// shown, else every plane of the cache, unscored), adds each plane's heading,
// sorts them for the list and builds the map layer's marks. The GUI thread
// only swaps the finished PlaneView in: PlaneLayer::setPlanes(), one map
// update() and PlaneTableModel::setView().
//
// Coalescing: at most one finished view waits for the GUI. A newer view
// replaces it, and viewReady() is emitted only when the slot was empty, so a
// busy GUI never gets a queue of stale updates.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/appcore/plane_controller.h"
#include "jetsked/core/plane.h"
#include "jetsked/core/worker.h"
#include "jetsked/gui/map_layers.h"

#include <QAbstractTableModel>
#include <QColor>
#include <QString>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace jetsked::gui {

/// A plane on the map and in the list, with its score if a path is shown.
struct ShownPlane {
    PlaneInfo plane;
    std::optional<aircraft::NearestPlane> score;
    /// Direction of travel [deg]: from the last two reports, else the feed's track.
    double heading_deg = 0.0;
};

/// The plane list in the list's order, and the matching map marks.
struct PlaneView {
    std::vector<ShownPlane> planes;
    std::vector<PlaneLayer::Plane> marks; ///< marks[i] is planes[i]
};

/// Halo and list colour for a scatter potential (100, 75, 50, else grey).
[[nodiscard]] QColor potentialColor(int potential);
/// The colour of planes while no path is shown (grey, no label).
[[nodiscard]] QColor idlePlaneColor();
/// The map label: call (or hex) and the altitude rounded to 100 m.
[[nodiscard]] QString planeLabel(const PlaneInfo &p);

/// Sort \p planes best first (by potential, then nearest the path; unscored
/// by altitude, highest first) and build the marks. Pure; any thread.
[[nodiscard]] PlaneView buildPlaneView(std::vector<ShownPlane> planes);

/// The scored planes of \p s with their headings from \p headings (by hex).
[[nodiscard]] std::vector<ShownPlane>
scoredPlanes(const appcore::PlaneSnapshot &s, const std::map<std::string, double, std::less<>> &headings);

class PlaneViewWorker : public Worker {
    Q_OBJECT

public:
    using Clock = std::chrono::system_clock;

    explicit PlaneViewWorker(std::shared_ptr<const aircraft::PlaneCache> cache,
                             std::chrono::milliseconds interval = std::chrono::milliseconds{1000},
                             QObject *parent = nullptr);
    ~PlaneViewWorker() override;
    PlaneViewWorker(const PlaneViewWorker &) = delete;
    PlaneViewWorker &operator=(const PlaneViewWorker &) = delete;

    /// PlaneController's newest result; thread-safe (connect it directly).
    /// With paths its scored planes are shown; without, every plane of the
    /// cache, re-read every interval.
    void setSnapshot(const appcore::PlaneSnapshot &s);
    /// Build a new view now instead of at the next interval.
    void refresh();
    /// The newest view not taken yet, or null.
    [[nodiscard]] std::shared_ptr<const PlaneView> take();

    /// One build on the calling thread (what run() does): stores the view
    /// for take() and returns it, or null if there was nothing new to show.
    std::shared_ptr<const PlaneView> updateOnce();

Q_SIGNALS:
    /// A view waits in take(). Emitted from the worker thread, once per
    /// waiting view; connect it queued.
    void viewReady();

protected:
    void run(std::stop_token stop) override;

private:
    std::shared_ptr<const aircraft::PlaneCache> m_cache;
    std::chrono::milliseconds m_interval;
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    bool m_dirty = true;
    /// Set while paths are shown: the latest scored snapshot.
    std::shared_ptr<const appcore::PlaneSnapshot> m_snapshot;
    bool m_snapshot_new = false; ///< m_snapshot not built yet
    std::shared_ptr<const PlaneView> m_ready;
};

/// The plane list's rows, straight from a PlaneView (no per-cell items; only
/// the visible cells are formatted).
class PlaneTableModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column : std::uint8_t { Call, Type, Alt, Potential, Dist, Minutes, ColumnCount };

    using QAbstractTableModel::QAbstractTableModel;

    /// Show \p view; rows are added or removed at the end and the rest
    /// updated in place, so the selection and scroll position stay.
    void setView(std::shared_ptr<const PlaneView> view);
    [[nodiscard]] const std::shared_ptr<const PlaneView> &view() const noexcept { return m_view; }
    /// The plane in \p row, or null.
    [[nodiscard]] const ShownPlane *plane(int row) const;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                      int role = Qt::DisplayRole) const override;

private:
    std::shared_ptr<const PlaneView> m_view = std::make_shared<const PlaneView>();
};

} // namespace jetsked::gui
