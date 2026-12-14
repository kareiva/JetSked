// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/plane_tracking.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QItemSelectionModel>
#include <QScopedValueRollback>
#include <QTableView>
#include <QWidget>

#include <cmath>
#include <utility>

namespace jetsked::gui {

QString trackName(const PlaneInfo &p)
{
    return QString::fromStdString(p.call.empty() ? p.hex : p.call);
}

QString trackReadout(const aircraft::TrackedPlane &t)
{
    const QString name = trackName(t.plane);
    if (!t.look)
        return PlaneTrackingController::tr("%1 — enter my locator for its direction").arg(name);
    // QString::arg with numbers formats in the C locale
    return PlaneTrackingController::tr("%1  az %2°  el %3°  %4 km")
        .arg(name)
        .arg(t.look->azimuth_deg, 0, 'f', 1)
        .arg(t.look->elevation_deg, 0, 'f', 1)
        .arg(t.look->distance_km, 0, 'f', 1);
}

QString trackDetails(const aircraft::TrackedPlane &t, const aircraft::PlaneTracker &tracker)
{
    QStringList lines;
    lines << PlaneTrackingController::tr("Tracking %1 (ICAO %2)")
                 .arg(trackName(t.plane), QString::fromStdString(t.plane.hex));
    lines << PlaneTrackingController::tr("Altitude: %1 m (%2 ft)")
                 .arg(std::lround(t.plane.alt_m))
                 .arg(std::lround(t.plane.alt_m / 0.3048));
    if (t.look && tracker.station()) {
        lines << PlaneTrackingController::tr("Slant range: %1 km").arg(t.look->slant_range_km, 0, 'f', 1);
        lines << PlaneTrackingController::tr("Seen from my antenna at %1 m above sea level, k = %2")
                     .arg(std::lround(tracker.station()->height_asl_m))
                     .arg(tracker.radiusKm() / geo::kEarthRadiusKm, 0, 'f', 2);
    }
    lines << PlaneTrackingController::tr("Click the plane again, or press Esc on the map, to stop tracking.");
    return lines.join(u'\n');
}

PlaneTrackingController::PlaneTrackingController(std::shared_ptr<const aircraft::PlaneCache> cache,
                                                 QTableView *table, PlaneTableModel *model,
                                                 std::shared_ptr<PlaneLayer> layer, QWidget *map,
                                                 QObject *parent)
    : QObject(parent), m_tracker(std::move(cache)), m_table(table), m_model(model), m_layer(std::move(layer)),
      m_map(map), m_clock([] { return Clock::now(); })
{
    m_listener = m_tracker.addListener(
        [this](aircraft::PlaneTracker::Event e, const aircraft::PlaneTracker &) { onEvent(e); });
    if (!m_table)
        return;
    // one tracked plane: one selected row
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->viewport()->installEventFilter(this);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &PlaneTrackingController::onSelectionChanged);
    connect(m_table, &QAbstractItemView::clicked, this,
            [this](const QModelIndex &index) { onRowClicked(index.row()); });
}

PlaneTrackingController::~PlaneTrackingController()
{
    m_tracker.removeListener(m_listener);
}

void PlaneTrackingController::setClock(std::function<Clock::time_point()> clock)
{
    m_clock = std::move(clock);
}

bool PlaneTrackingController::track(const std::string &hex)
{
    const bool ok = m_tracker.track(hex, m_clock());
    if (ok)
        selectRow(trackedRow(), true);
    return ok;
}

bool PlaneTrackingController::toggle(const std::string &hex)
{
    if (m_tracker.isTracking() && m_tracker.hex() == hex) {
        stop();
        return false;
    }
    return track(hex);
}

void PlaneTrackingController::stop()
{
    m_tracker.stop();
}

void PlaneTrackingController::update()
{
    m_tracker.update(m_clock());
}

void PlaneTrackingController::showView(std::shared_ptr<const PlaneView> view)
{
    if (!view)
        view = std::make_shared<const PlaneView>();
    {
        // rows removed under the selection move Qt's current row to another
        // plane: not a pick by the user
        const QScopedValueRollback guard(m_syncing, true);
        if (m_layer)
            m_layer->setPlanes(view->marks);
        if (m_model)
            m_model->setView(std::move(view));
    }
    syncView();
    if (m_map)
        m_map->update();
}

void PlaneTrackingController::syncView()
{
    selectRow(trackedRow(), false);
}

void PlaneTrackingController::onEvent(aircraft::PlaneTracker::Event event)
{
    using Event = aircraft::PlaneTracker::Event;
    switch (event) {
    case Event::Started:
        syncView();
        Q_EMIT trackingChanged(true);
        Q_EMIT updated();
        break;
    case Event::Updated: Q_EMIT updated(); break;
    case Event::Lost:
        syncView();
        Q_EMIT trackingChanged(false);
        Q_EMIT lost(m_tracker.lost() ? trackName(m_tracker.lost()->plane) : QString());
        break;
    case Event::Stopped:
        syncView();
        Q_EMIT trackingChanged(false);
        break;
    }
}

bool PlaneTrackingController::eventFilter(QObject *watched, QEvent *event)
{
    // remember what was tracked before the press changes the selection: a
    // click on that row stops tracking (a double click sends no second press)
    if (m_table && watched == m_table->viewport() && event->type() == QEvent::MouseButtonPress)
        m_hex_at_press = m_tracker.hex();
    return QObject::eventFilter(watched, event);
}

void PlaneTrackingController::onSelectionChanged()
{
    if (m_syncing || !m_table)
        return;
    // only a newly selected row starts tracking; an empty selection (rows
    // removed under it, Ctrl+click) does not stop it
    const auto rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return;
    const ShownPlane *sp = m_model->plane(rows.front().row());
    if (sp && sp->plane.hex != m_tracker.hex())
        (void)m_tracker.track(sp->plane.hex, m_clock());
}

void PlaneTrackingController::onRowClicked(int row)
{
    const ShownPlane *sp = m_model->plane(row);
    const std::string before = std::exchange(m_hex_at_press, std::string());
    if (sp && !before.empty() && sp->plane.hex == before && m_tracker.hex() == before)
        stop(); // a click on the tracked row
}

int PlaneTrackingController::trackedRow() const
{
    if (!m_tracker.isTracking() || !m_model)
        return -1;
    const auto &planes = m_model->view()->planes;
    for (std::size_t i = 0; i < planes.size(); ++i)
        if (planes[i].plane.hex == m_tracker.hex())
            return static_cast<int>(i);
    return -1;
}

void PlaneTrackingController::selectRow(int row, bool scroll)
{
    if (m_layer) {
        const auto before = m_layer->selected();
        m_layer->setSelected(row >= 0 ? std::optional<std::size_t>(static_cast<std::size_t>(row))
                                      : std::nullopt);
        if (m_map && before != m_layer->selected())
            m_map->update();
    }
    if (!m_table)
        return;
    QItemSelectionModel *sel = m_table->selectionModel();
    const QScopedValueRollback guard(m_syncing, true);
    if (row < 0) {
        if (sel->hasSelection())
            sel->clearSelection();
    } else {
        const QModelIndex index = m_model->index(row, 0);
        if (!sel->isRowSelected(row, {}) || sel->selectedRows().size() != 1)
            sel->select(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (sel->currentIndex().row() != row)
            sel->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
        if (scroll)
            m_table->scrollTo(index);
    }
}

} // namespace jetsked::gui
