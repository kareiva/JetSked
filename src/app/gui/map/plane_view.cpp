// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/plane_view.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace jetsked::gui {

QColor potentialColor(int potential)
{
    switch (potential) {
    case 100: return {200, 0, 200}; // magenta: usable now
    case 75: return {220, 60, 0};   // heading in, will be high enough
    case 50: return {230, 150, 0};  // close in altitude
    default: return {110, 110, 110};
    }
}

QColor idlePlaneColor()
{
    return {150, 150, 150};
}

QString planeLabel(const PlaneInfo &p)
{
    const QString name = QString::fromStdString(p.call.empty() ? p.hex : p.call);
    return QStringLiteral("%1 %2").arg(name).arg(std::lround(p.alt_m / 100.0) * 100);
}

PlaneView buildPlaneView(std::vector<ShownPlane> planes)
{
    // best first: by potential, then nearest the path; unscored by altitude
    std::ranges::stable_sort(planes, [](const ShownPlane &a, const ShownPlane &b) {
        const int pa = a.score ? a.score->potential : -1;
        const int pb = b.score ? b.score->potential : -1;
        if (pa != pb)
            return pa > pb;
        if (a.score && b.score)
            return a.score->qrb_km < b.score->qrb_km;
        return a.plane.alt_m > b.plane.alt_m;
    });
    PlaneView v;
    v.marks.reserve(planes.size());
    for (const auto &sp : planes) {
        // no path yet: plain grey and unlabelled (UX.md rule 18), still clickable
        if (!sp.score) {
            v.marks.push_back({.position = sp.plane.position,
                               .heading_deg = sp.heading_deg,
                               .label = {},
                               .color = idlePlaneColor(),
                               .halo = {}});
            continue;
        }
        const int potential = sp.score->potential;
        v.marks.push_back({.position = sp.plane.position,
                           .heading_deg = sp.heading_deg,
                           .label = planeLabel(sp.plane),
                           .color = PlaneLayer::altitudeColor(sp.plane.alt_m),
                           .halo = potential > 0 ? potentialColor(potential) : QColor()});
    }
    v.planes = std::move(planes);
    return v;
}

namespace {

double headingOf(const PlaneInfo &p, const std::map<std::string, double, std::less<>> &headings)
{
    // the direction between the last two reports; the feed's track until then
    const auto h = headings.find(p.hex);
    return h != headings.end() ? h->second : p.track_deg;
}

} // namespace

std::vector<ShownPlane> scoredPlanes(const appcore::PlaneSnapshot &s,
                                     const std::map<std::string, double, std::less<>> &headings)
{
    std::vector<ShownPlane> out;
    out.reserve(s.planes.size());
    for (const auto &a : s.planes)
        out.push_back(
            {.plane = a.info.plane, .score = a.info, .heading_deg = headingOf(a.info.plane, headings)});
    return out;
}

PlaneViewWorker::PlaneViewWorker(std::shared_ptr<const aircraft::PlaneCache> cache,
                                 std::chrono::milliseconds interval, QObject *parent)
    : Worker(parent), m_cache(std::move(cache)), m_interval(interval)
{}

PlaneViewWorker::~PlaneViewWorker()
{
    stop();
}

void PlaneViewWorker::setSnapshot(const appcore::PlaneSnapshot &s)
{
    auto copy = s.paths.empty() ? nullptr : std::make_shared<const appcore::PlaneSnapshot>(s);
    {
        const std::scoped_lock lock(m_mutex);
        // without paths the worker reads the cache itself every interval:
        // only the switch back to that needs a wake-up
        if (!copy && !m_snapshot)
            return;
        m_snapshot = std::move(copy);
        m_snapshot_new = true;
        m_dirty = true;
    }
    m_wake.notify_all();
}

void PlaneViewWorker::refresh()
{
    {
        const std::scoped_lock lock(m_mutex);
        m_snapshot_new = true;
        m_dirty = true;
    }
    m_wake.notify_all();
}

std::shared_ptr<const PlaneView> PlaneViewWorker::take()
{
    const std::scoped_lock lock(m_mutex);
    return std::exchange(m_ready, nullptr);
}

std::shared_ptr<const PlaneView> PlaneViewWorker::updateOnce()
{
    std::shared_ptr<const appcore::PlaneSnapshot> snapshot;
    {
        const std::scoped_lock lock(m_mutex);
        snapshot = m_snapshot;
        const bool fresh = std::exchange(m_snapshot_new, false);
        m_dirty = false;
        if (snapshot && !fresh)
            return nullptr; // scored planes: wait for the next snapshot
    }
    const auto headings = m_cache ? m_cache->headings() : std::map<std::string, double, std::less<>>{};
    std::vector<ShownPlane> planes;
    if (snapshot) {
        planes = scoredPlanes(*snapshot, headings);
    } else if (m_cache) {
        // no path: every plane the feeds report, unscored
        for (auto &p : m_cache->getAll(Clock::now())) {
            const double heading = headingOf(p, headings);
            planes.push_back({.plane = std::move(p), .score = std::nullopt, .heading_deg = heading});
        }
    }
    auto view = std::make_shared<const PlaneView>(buildPlaneView(std::move(planes)));
    bool notify = false;
    {
        const std::scoped_lock lock(m_mutex);
        notify = !m_ready; // a waiting view is replaced, not queued behind
        m_ready = view;
    }
    if (notify)
        Q_EMIT viewReady();
    return view;
}

void PlaneViewWorker::run(std::stop_token stop)
{
    while (!stop.stop_requested()) {
        (void)updateOnce();
        std::unique_lock lock(m_mutex);
        (void)m_wake.wait_for(lock, stop, m_interval, [this] { return m_dirty; });
    }
}

void PlaneTableModel::setView(std::shared_ptr<const PlaneView> view)
{
    if (!view)
        view = std::make_shared<const PlaneView>();
    const int before = rowCount();
    const auto after = static_cast<int>(view->planes.size());
    if (after > before) {
        beginInsertRows({}, before, after - 1);
        m_view = std::move(view);
        endInsertRows();
    } else if (after < before) {
        beginRemoveRows({}, after, before - 1);
        m_view = std::move(view);
        endRemoveRows();
    } else {
        m_view = std::move(view);
    }
    const int changed = std::min(before, after);
    if (changed > 0)
        Q_EMIT dataChanged(index(0, 0), index(changed - 1, ColumnCount - 1));
}

const ShownPlane *PlaneTableModel::plane(int row) const
{
    if (row < 0 || std::cmp_greater_equal(row, m_view->planes.size()))
        return nullptr;
    return &m_view->planes[static_cast<std::size_t>(row)];
}

int PlaneTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_view->planes.size());
}

int PlaneTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant PlaneTableModel::data(const QModelIndex &index, int role) const
{
    const ShownPlane *sp = plane(index.row());
    if (!sp)
        return {};
    const PlaneInfo &p = sp->plane;
    const auto &score = sp->score;
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Call: return QString::fromStdString(p.call.empty() ? p.hex : p.call);
        case Type: return QString::fromStdString(p.type);
        case Alt: return QString::number(std::lround(p.alt_m));
        case Potential: return score ? QString::number(score->potential) : QString();
        case Dist: return score ? QString::number(score->qrb_km, 'f', 1) : QString();
        case Minutes: return score && score->minutes ? QString::number(*score->minutes) : QString();
        default: return {};
        }
    case Qt::TextAlignmentRole:
        return QVariant::fromValue(index.column() >= Alt ? Qt::AlignRight | Qt::AlignVCenter
                                                         : Qt::AlignLeft | Qt::AlignVCenter);
    case Qt::ForegroundRole:
        if (index.column() == Potential && score)
            return potentialColor(score->potential);
        return {};
    default: return {};
    }
}

QVariant PlaneTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QAbstractTableModel::headerData(section, orientation, role);
    switch (section) {
    case Call: return tr("Call");
    case Type: return tr("Type");
    case Alt: return tr("Alt [m]");
    case Potential: return tr("Pot.");
    case Dist: return tr("Dist [km]");
    case Minutes: return tr("Min");
    default: return {};
    }
}

} // namespace jetsked::gui
