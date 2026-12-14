// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The tracked plane in the window: keeps the plane list's selection, the map's
// highlight and the aircraft::PlaneTracker in step.
//
// - A row picked in the plane list (mouse or keyboard) is tracked; a click on
//   the tracked row stops tracking.
// - toggle() is the map's click on a plane: track it, or stop if it is the
//   tracked one.
// - showView() puts a new PlaneView into the map layer and the list (use it
//   instead of PlaneLayer::setPlanes/PlaneTableModel::setView: the rows
//   change under the selection, which must not count as the user's pick);
//   the list selects the tracked plane's row and the map rings it (neither,
//   while it is not shown).
// - update() after new positions: new values, or Event::Lost.
//
// Port of the selection part of AirScout/MapDlg.cs:gm_Main_OnMarkerClick
// (with tracking on, a click selects one plane or deselects it); upstream had
// no plane list to keep in step.

#include "jetsked/aircraft/plane_tracker.h"
#include "jetsked/gui/map_layers.h"
#include "jetsked/gui/plane_view.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <chrono>
#include <functional>
#include <memory>
#include <string>

class QTableView;
class QWidget;

namespace jetsked::gui {

/// The compact read-out: "DLH4AB  az 123.4°  el 2.1°  245.3 km" (C locale);
/// without a station only the name and a hint.
[[nodiscard]] QString trackReadout(const aircraft::TrackedPlane &t);
/// Details for the read-out's tooltip: altitude, slant range, my station's height.
[[nodiscard]] QString trackDetails(const aircraft::TrackedPlane &t, const aircraft::PlaneTracker &tracker);
/// The plane's name in messages: its call, else its hex.
[[nodiscard]] QString trackName(const PlaneInfo &p);

class PlaneTrackingController : public QObject {
    Q_OBJECT

public:
    using Clock = std::chrono::system_clock;

    /// \p table shows \p model; \p map is repainted when the highlight changes.
    PlaneTrackingController(std::shared_ptr<const aircraft::PlaneCache> cache, QTableView *table,
                            PlaneTableModel *model, std::shared_ptr<PlaneLayer> layer, QWidget *map,
                            QObject *parent = nullptr);
    ~PlaneTrackingController() override;
    PlaneTrackingController(const PlaneTrackingController &) = delete;
    PlaneTrackingController &operator=(const PlaneTrackingController &) = delete;

    [[nodiscard]] aircraft::PlaneTracker &tracker() noexcept { return m_tracker; }
    [[nodiscard]] const aircraft::PlaneTracker &tracker() const noexcept { return m_tracker; }
    /// The time source; default Clock::now (tests pass their own).
    void setClock(std::function<Clock::time_point()> clock);

    /// Track \p hex and show it in the list and on the map.
    bool track(const std::string &hex);
    /// The map's click on a plane: stop if \p hex is tracked, else track it.
    /// Returns whether \p hex is tracked afterwards.
    bool toggle(const std::string &hex);
    void stop();
    /// Read the tracked plane's position again (after new reports).
    void update();
    /// Show \p view on the map layer and in the list, then syncView().
    void showView(std::shared_ptr<const PlaneView> view);
    /// Select and ring the tracked plane in what the list and the map show.
    void syncView();

Q_SIGNALS:
    void trackingChanged(bool tracking);
    /// New values (position or station) while tracking.
    void updated();
    /// The tracked plane disappeared from the feeds; tracking has stopped.
    void lost(const QString &name);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void onEvent(aircraft::PlaneTracker::Event event);
    void onSelectionChanged();
    void onRowClicked(int row);
    /// The tracked plane's row in the current view, or -1.
    [[nodiscard]] int trackedRow() const;
    void selectRow(int row, bool scroll);

    aircraft::PlaneTracker m_tracker;
    QPointer<QTableView> m_table;
    PlaneTableModel *m_model = nullptr;
    std::shared_ptr<PlaneLayer> m_layer;
    QPointer<QWidget> m_map;
    std::function<Clock::time_point()> m_clock;
    std::size_t m_listener = 0;
    bool m_syncing = false;     ///< selection changes made here, not by the user
    std::string m_hex_at_press; ///< tracked when the mouse was pressed in the list
};

} // namespace jetsked::gui
