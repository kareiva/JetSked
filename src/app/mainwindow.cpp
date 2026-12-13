// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "mainwindow.h"

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/aircraft/plane_checker.h"
#include "jetsked/core/band.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/elevation/downloader.h"
#include "jetsked/elevation/model.h"
#include "jetsked/gui/about_dialog.h"
#include "jetsked/gui/disclaimer_dialog.h"
#include "jetsked/gui/elevation_chart.h"
#include "jetsked/gui/first_run_wizard.h"
#include "jetsked/gui/options_dialog.h"
#include "jetsked/gui/secret_store.h"
#include "jetsked/gui/slippy_map.h"
#include "jetsked/maps/provider.h"
#include "jetsked/maps/tile_cache.h"
#include "jetsked/maps/tile_fetcher.h"
#include "jetsked/planefeeds/readsb_feed.h"
#include "jetsked/version.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCursor>
#include <QDockWidget>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <utility>

namespace jetsked::app {

namespace {

namespace el = elevation;
using Clock = std::chrono::system_clock;

constexpr std::chrono::seconds kFeedInterval{5};
constexpr double kNearRadiusKm = 500.0; ///< downloaded first, around my station
constexpr double kClickRadiusPx = 16.0; ///< a click this close to a plane selects it

QColor potentialColor(int potential)
{
    switch (potential) {
    case 100: return {200, 0, 200}; // magenta: usable now
    case 75: return {220, 60, 0};   // heading in, will be high enough
    case 50: return {230, 150, 0};  // close in altitude
    default: return {110, 110, 110};
    }
}

QString planeLabel(const PlaneInfo &p)
{
    const QString name = QString::fromStdString(p.call.empty() ? p.hex : p.call);
    return QStringLiteral("%1 %2").arg(name).arg(std::lround(p.alt_m / 100.0) * 100);
}

QTableWidgetItem *cell(const QString &text, Qt::Alignment align = Qt::AlignLeft | Qt::AlignVCenter)
{
    auto *item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    item->setTextAlignment(align);
    return item;
}

/// The chart's profile from a path the worker already built (no I/O here).
gui::PathProfile profileOf(const appcore::PathView &v, double max_alt_m)
{
    gui::PathProfile p;
    p.distance_km = v.distance_km;
    p.max_alt_m = max_alt_m;
    p.h1_m = v.result.my.antennaAslM();
    p.h2_m = v.result.dx.antennaAslM();
    p.valid = v.result.complete;
    for (std::size_t i = 0; i < v.terrain_m.size(); ++i)
        p.terrain.push_back({static_cast<double>(i), v.terrain_m[i]});
    for (std::size_t i = 0; i < v.los_m.size(); ++i)
        p.line_of_sight.push_back({static_cast<double>(i), v.los_m[i]});
    for (std::size_t i = 0; i < v.info_points.size(); ++i) {
        const auto &ip = v.info_points[i];
        p.min_h1.push_back({ip.dist_km, std::min(ip.h1_m, max_alt_m * 2.0)});
        p.min_h2.push_back({ip.dist_km, std::min(ip.h2_m, max_alt_m * 2.0)});
        if (i < v.min_h_m.size())
            p.min_h.push_back({ip.dist_km, v.min_h_m[i]});
        if (i < v.terrain_m.size())
            p.f1_clearance.push_back({ip.dist_km, v.terrain_m[i] + ip.f1_m});
    }
    return p;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_paths(Paths::resolve()), m_path_layer(std::make_shared<gui::PathLayer>()),
      m_plane_layer(std::make_shared<gui::PlaneLayer>()),
      m_grid_layer(std::make_shared<gui::LocatorGridLayer>()),
      m_secrets(std::make_unique<gui::KeychainSecretStore>()),
      m_plane_cache(std::make_shared<aircraft::PlaneCache>())
{
    setWindowTitle(tr("JetSked %1").arg(QString::fromLatin1(kVersion)));
    if (auto s = Settings::load(m_paths.settingsFile()))
        m_settings = std::move(*s);
    else
        QMessageBox::warning(this, tr("Settings"),
                             tr("%1\nJetSked starts with default settings.").arg(s.error().message));

    buildUi();
    buildMenus();
    loadFields();

    // map tiles: fetched in their own thread, cached in maps.db3
    m_tiles = new maps::TileFetcher({.cache_file = maps::TileCache::defaultFile(m_paths.cache),
                                     .max_parallel = 2,
                                     .backoff = std::chrono::seconds{60}});
    m_tiles->moveToThread(&m_tile_thread);
    connect(&m_tile_thread, &QThread::finished, m_tiles, &QObject::deleteLater);
    connect(m_map, &gui::SlippyMapWidget::tilesWanted, m_tiles, &maps::TileFetcher::request);
    connect(m_tiles, &maps::TileFetcher::tileReady, m_map, &gui::SlippyMapWidget::setTile);
    m_tile_thread.setObjectName(QStringLiteral("jetsked-tiles"));
    m_tile_thread.start();
    applyMapProvider(m_settings.map_provider);

    openElevation();
    restartFeed();
    if (m_settings.elevation_pending_area) {
        statusBar()->showMessage(tr("Resuming the elevation download…"), 5000);
        downloadElevation(*m_settings.elevation_pending_area);
    }

    m_idle_planes = new QTimer(this);
    m_idle_planes->setInterval(2000);
    connect(m_idle_planes, &QTimer::timeout, this, &MainWindow::refreshIdlePlanes);
    m_idle_planes->start();

    showPath();
}

MainWindow::~MainWindow()
{
    m_download.request_stop();
    if (m_download.joinable())
        m_download.join();
    m_plane_controller.reset();
    m_path_controller.reset();
    m_feed.reset();
    m_tile_thread.quit();
    m_tile_thread.wait();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveSettings();
    event->accept();
}

void MainWindow::buildUi()
{
    m_map = new gui::SlippyMapWidget(this);
    m_map->addLayer(m_grid_layer);
    m_map->addLayer(m_path_layer);
    m_map->addLayer(m_plane_layer);
    setCentralWidget(m_map);

    // stations and band
    auto *bar = addToolBar(tr("Path"));
    bar->setObjectName(QStringLiteral("path-toolbar"));
    const auto edit = [this, bar](const QString &label, const QString &placeholder, int width) {
        bar->addWidget(new QLabel(label + QLatin1Char(' '), this));
        auto *e = new QLineEdit(this);
        e->setPlaceholderText(placeholder);
        e->setMaximumWidth(width);
        connect(e, &QLineEdit::returnPressed, this, &MainWindow::showPath);
        bar->addWidget(e);
        return e;
    };
    m_my_call = edit(tr("My call"), tr("call"), 110);
    m_my_loc = edit(tr("loc"), tr("KO24pq"), 110);
    bar->addSeparator();
    m_dx_call = edit(tr("DX call"), tr("call"), 110);
    m_dx_loc = edit(tr("loc"), tr("JO62qm"), 110);
    bar->addSeparator();
    bar->addWidget(new QLabel(tr("Band "), this));
    m_band = new QComboBox(this);
    for (const Band b : bands::kAll)
        m_band->addItem(QString::fromLatin1(bands::label(b)), QString::fromLatin1(bands::enumName(b)));
    connect(m_band, &QComboBox::currentIndexChanged, this, &MainWindow::showPath);
    bar->addWidget(m_band);
    auto *show = new QPushButton(tr("Show path"), this);
    connect(show, &QPushButton::clicked, this, &MainWindow::showPath);
    bar->addWidget(show);

    // elevation chart
    m_chart = new gui::ElevationChart(this);
    m_chart->setMinimumHeight(180);
    auto *chart_dock = new QDockWidget(tr("Path profile"), this);
    chart_dock->setObjectName(QStringLiteral("chart-dock"));
    chart_dock->setWidget(m_chart);
    addDockWidget(Qt::BottomDockWidgetArea, chart_dock);

    // planes
    m_planes_table = new QTableWidget(0, 6, this);
    m_planes_table->setHorizontalHeaderLabels(
        {tr("Call"), tr("Type"), tr("Alt [m]"), tr("Pot."), tr("Dist [km]"), tr("Min")});
    m_planes_table->verticalHeader()->hide();
    m_planes_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_planes_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_planes_table->setSortingEnabled(false);
    auto *planes_dock = new QDockWidget(tr("Planes"), this);
    planes_dock->setObjectName(QStringLiteral("planes-dock"));
    planes_dock->setWidget(m_planes_table);
    addDockWidget(Qt::RightDockWidgetArea, planes_dock);

    m_status_path = new QLabel(this);
    m_status_feed = new QLabel(this);
    m_status_elevation = new QLabel(this);
    statusBar()->addWidget(m_status_path, 1);
    statusBar()->addPermanentWidget(m_status_elevation);
    statusBar()->addPermanentWidget(m_status_feed);

    // elevation download progress: in the status bar, the app stays usable
    m_download_box = new QWidget(this);
    auto *dl_layout = new QHBoxLayout(m_download_box);
    dl_layout->setContentsMargins(0, 0, 0, 0);
    m_download_label = new QLabel(m_download_box);
    m_download_bar = new QProgressBar(m_download_box);
    m_download_bar->setMaximumWidth(160);
    m_download_bar->setTextVisible(true);
    auto *cancel = new QToolButton(m_download_box);
    cancel->setText(tr("Stop"));
    cancel->setToolTip(tr("Stop the elevation download (tiles already downloaded are kept)"));
    connect(cancel, &QToolButton::clicked, this, [this] {
        m_download_cancelled = true;
        m_download.request_stop();
    });
    dl_layout->addWidget(m_download_label);
    dl_layout->addWidget(m_download_bar);
    dl_layout->addWidget(cancel);
    statusBar()->addPermanentWidget(m_download_box);
    m_download_box->hide();

    // double-click in the list: show the plane on the map
    connect(m_planes_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row < 0 || std::cmp_greater_equal(row, m_shown.size()))
            return;
        const ShownPlane &sp = m_shown[static_cast<std::size_t>(row)];
        m_map->setCenter(sp.plane.position);
        showPlaneInfo(sp, m_map->mapToGlobal(m_map->rect().center()));
    });

    // click on the map: a plane shows its details; elsewhere it sets the DX
    // locator (Shift: my locator)
    connect(m_map, &gui::SlippyMapWidget::clicked, this, [this](const geo::GeoPoint &g) {
        const auto view = m_map->viewport();
        const QPointF at = view.toScreen(g);
        const ShownPlane *hit = nullptr;
        double best = kClickRadiusPx;
        for (const auto &sp : m_shown) {
            const QPointF d = view.toScreen(sp.plane.position) - at;
            const double dist = std::hypot(d.x(), d.y());
            if (dist <= best) {
                best = dist;
                hit = &sp;
            }
        }
        if (hit) {
            showPlaneInfo(*hit, QCursor::pos());
            return;
        }
        const auto loc = maidenhead::fromLatLon(g, true, 3);
        if (!loc)
            return;
        const bool mine = QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier);
        (mine ? m_my_loc : m_dx_loc)->setText(QString::fromStdString(*loc));
        if (!mine)
            m_dx_call->clear();
        showPath();
    });
    resize(1280, 860);
}

void MainWindow::buildMenus()
{
    auto *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    auto *view = menuBar()->addMenu(tr("&View"));
    auto *grid = view->addAction(tr("Locator &grid"));
    grid->setCheckable(true);
    grid->setChecked(true);
    connect(grid, &QAction::toggled, this, [this](bool on) {
        m_grid_layer->setVisible(on);
        m_map->update();
    });
    auto *terrain = view->addAction(tr("Profile: &terrain and line of sight"));
    terrain->setCheckable(true);
    connect(terrain, &QAction::toggled, this, [this](bool on) {
        m_chart->setView(on ? gui::ElevationChart::View::Terrain : gui::ElevationChart::View::Path);
    });
    auto *providers = view->addMenu(tr("&Map"));
    m_provider_group = new QActionGroup(this);
    for (const auto &p : maps::builtinProviders()) {
        auto *a = providers->addAction(p.name);
        a->setCheckable(true);
        a->setChecked(p.key == m_settings.map_provider);
        m_provider_group->addAction(a);
        connect(a, &QAction::triggered, this, [this, key = p.key] {
            m_settings.map_provider = key;
            applyMapProvider(key);
        });
    }

    auto *elev = menuBar()->addMenu(tr("&Elevation"));
    elev->addAction(tr("&Download for the visible map area"), this, &MainWindow::downloadVisibleArea);

    auto *planes = menuBar()->addMenu(tr("&Planes"));
    planes->addAction(tr("Own &receiver URL…"), this, &MainWindow::setFeedUrl);

    auto *settings = menuBar()->addMenu(tr("&Settings"));
    settings->addAction(tr("&Options…"), this, &MainWindow::showOptions);
    settings->addAction(tr("First-run &wizard…"), this, &MainWindow::runWizard);

    auto *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&About JetSked"), this, &MainWindow::showAbout);
    help->addAction(tr("About &Qt"), qApp, &QApplication::aboutQt);
}

void MainWindow::loadFields()
{
    m_my_call->setText(m_settings.my_call);
    m_my_loc->setText(m_settings.my_loc);
    m_dx_call->setText(m_settings.dx_call);
    m_dx_loc->setText(m_settings.dx_loc);
    const QSignalBlocker block(m_band);
    const int i = m_band->findData(m_settings.band);
    m_band->setCurrentIndex(i >= 0 ? i : m_band->findData(QStringLiteral("B144M")));
    if (const auto c = maidenhead::toLatLon(m_settings.my_loc.toStdString())) {
        m_map->setCenter(*c);
        m_map->setZoom(6);
    }
}

void MainWindow::saveSettings()
{
    m_settings.my_call = m_my_call->text().trimmed().toUpper();
    m_settings.my_loc = m_my_loc->text().trimmed();
    m_settings.dx_call = m_dx_call->text().trimmed().toUpper();
    m_settings.dx_loc = m_dx_loc->text().trimmed();
    m_settings.band = m_band->currentData().toString();
    if (auto r = m_settings.save(m_paths.settingsFile()); !r)
        statusBar()->showMessage(r.error().message, 10'000);
}

void MainWindow::openElevation()
{
    const auto model = el::model::parse(m_settings.elevation_model.toStdString()).value_or(el::Model::Glo90);
    const std::filesystem::path root = std::filesystem::path(m_paths.data.toStdString()) / "elevation";
    const el::Downloader dl(QUrl(m_settings.elevation_mirror_url), root);
    std::vector<el::Model> chain{model};
    if (model == el::Model::Glo30)
        chain.push_back(el::Model::Glo90);

    // the path worker holds a pointer to the source: stop it first
    m_path_controller.reset();
    m_stores.clear();
    m_elevation.reset();
    std::vector<const el::TileStore *> ptrs;
    std::size_t tiles = 0;
    for (const el::Model m : chain) {
        auto manifest = dl.localManifest(m);
        if (!manifest)
            continue;
        std::set<el::TileKey> keys;
        for (const auto &[k, t] : manifest->tiles)
            keys.insert(k);
        auto store = std::make_unique<el::TileStore>(root / el::model::name(m), m);
        store->setPublishedTiles(std::move(keys));
        ptrs.push_back(store.get());
        m_stores.push_back(std::move(store));
        tiles += manifest->tiles.size();
    }
    if (!ptrs.empty()) {
        m_elevation = std::make_unique<el::ElevationSource>(ptrs);
        m_status_elevation->setText(tr("Elevation: %1").arg(QString::fromLatin1(el::model::name(model))));
    } else {
        m_status_elevation->setText(tr("Elevation: none (flat terrain) — Elevation ▸ Download"));
    }
    Q_UNUSED(tiles);
    restartPathController();
}

void MainWindow::restartPathController()
{
    m_path_controller.reset();
    net::NearestService::Config c;
    c.settings = m_settings;
    c.model = el::model::parse(m_settings.elevation_model.toStdString()).value_or(el::Model::Glo90);
    c.source = m_elevation.get();
    c.data_dir = m_paths.data;
    c.planes = m_plane_cache;
    c.params.max_alt_m = m_settings.planes_max_alt_m;
    m_path_controller = std::make_unique<appcore::PathController>(c);
    connect(m_path_controller.get(), &appcore::PathController::pathsReady, this, &MainWindow::onPaths);

    if (!m_plane_controller) {
        appcore::PlaneOptions o;
        o.nearest.max_alt_m = m_settings.planes_max_alt_m;
        m_plane_controller = std::make_unique<appcore::PlaneController>(m_plane_cache, o);
        connect(m_plane_controller.get(), &appcore::PlaneController::planesUpdated, this,
                &MainWindow::onPlanes);
        m_plane_controller->start();
    }
}

void MainWindow::restartFeed()
{
    m_feed.reset();
    if (m_settings.feed_url.isEmpty()) {
        m_status_feed->setText(tr("No plane feed — Planes ▸ Own receiver URL"));
        return;
    }
    m_feed = std::make_unique<planefeeds::FeedRunner>(
        std::make_unique<planefeeds::ReadsbFeed>(QUrl(m_settings.feed_url)), *m_plane_cache);
    const planefeeds::FeedArgs args{
        .area = {}, .my = {}, .min_alt_m = 0.0, .max_alt_m = aircraft::kMaxAltitudeM};
    const QPointer<MainWindow> self(this);
    // the user's own receiver has no terms to accept
    auto r = m_feed->start(args, kFeedInterval, false, [self](const planefeeds::FeedStatus &s) {
        // called on the feed thread
        QMetaObject::invokeMethod(
            qApp,
            [self, s] {
                if (self)
                    self->onFeedStatus(s);
            },
            Qt::QueuedConnection);
    });
    if (!r) {
        m_status_feed->setText(tr("Feed: %1").arg(r.error().message));
        m_feed.reset();
        return;
    }
    m_status_feed->setText(tr("Feed: connecting to %1").arg(QUrl(m_settings.feed_url).host()));
}

void MainWindow::onFeedStatus(const planefeeds::FeedStatus &s)
{
    if (!s.error.isEmpty())
        m_status_feed->setText(tr("Feed error: %1").arg(s.error));
    else
        m_status_feed->setText(tr("Feed: %1 planes, %2 usable").arg(s.received).arg(s.accepted));
}

void MainWindow::applyMapProvider(const QString &key)
{
    const auto provider = maps::providerByKey(key).value_or(maps::builtinProviders().front());
    m_map->setProvider(provider);
    const auto send = [this, provider](const QString &api_key) {
        QMetaObject::invokeMethod(
            m_tiles, [f = m_tiles, provider, api_key] { f->setProvider(provider, api_key); },
            Qt::QueuedConnection);
        m_map->setZoom(m_map->viewport().zoom()); // ask for the tiles again
    };
    if (!provider.needs_api_key) {
        send({});
        return;
    }
    m_secrets->read(QString(gui::secret_keys::kThunderforestApiKey), this,
                    [this, send](const std::optional<QString> &value, const QString &) {
                        if (!value || value->isEmpty()) {
                            QMessageBox::information(this, tr("Map"),
                                                     tr("This map needs your own Thunderforest API key. "
                                                        "Enter it under Settings ▸ Options ▸ Map."));
                            m_settings.map_provider = QStringLiteral("osm");
                            applyMapProvider(m_settings.map_provider);
                            return;
                        }
                        send(*value);
                    });
}

void MainWindow::showPath()
{
    if (!m_path_controller)
        return;
    const QString my_call = m_my_call->text().trimmed().toUpper();
    const QString my_loc = m_my_loc->text().trimmed();
    const QString dx_loc = m_dx_loc->text().trimmed();
    QString dx_call = m_dx_call->text().trimmed().toUpper();
    if (!maidenhead::isValid(my_loc.toStdString()) || !maidenhead::isValid(dx_loc.toStdString())) {
        m_status_path->setText(tr("Enter my locator and a DX locator (or click the map) to show a path."));
        return;
    }
    if (dx_call.isEmpty())
        dx_call = QStringLiteral("DX"); // a locator alone (clicked on the map)
    appcore::PathRequest r;
    r.band = bands::parseEnumName(m_band->currentData().toString().toStdString()).value_or(Band::B144M);
    r.mode = appcore::PathMode::Single;
    r.my = {.call = (my_call.isEmpty() ? QStringLiteral("MY") : my_call).toStdString(),
            .loc = my_loc.toStdString()};
    r.dx = {.call = dx_call.toStdString(), .loc = dx_loc.toStdString()};
    r.planes_max_alt_m = m_settings.planes_max_alt_m;
    r.terrain_profile = true;
    m_path_generation = m_path_controller->request(r);
    m_status_path->setText(tr("Calculating the path…"));
}

void MainWindow::onPaths(const appcore::PathSet &set)
{
    if (set.generation != m_path_generation)
        return; // an older request
    std::vector<gui::PathLayer::Path> lines;
    if (!set.errors.empty())
        m_status_path->setText(set.errors.front());
    m_have_paths = !set.paths.empty();
    for (const auto &v : set.paths) {
        // the stretches both stations can use: green, under the path line
        for (const auto &stretch : v.visible)
            if (stretch.size() > 1)
                lines.push_back({.from = stretch.front(),
                                 .to = stretch.back(),
                                 .color = QColor(0, 170, 60, 170),
                                 .width_px = 7.0,
                                 .label = {}});
        lines.push_back({.from = v.result.my.site.location.position,
                         .to = v.result.dx.site.location.position,
                         .color = QColor(200, 0, 0),
                         .width_px = 2.0,
                         .label = m_dx_call->text().trimmed().toUpper()});
        m_chart->setProfile(profileOf(v, m_settings.planes_max_alt_m));
        m_chart->setStationLabels(m_my_call->text().trimmed().toUpper(),
                                  m_dx_call->text().trimmed().toUpper());
        m_status_path->setText(
            tr("%1 km, %2°%3")
                .arg(v.distance_km, 0, 'f', 1)
                .arg(v.bearing12_deg, 0, 'f', 1)
                .arg(v.result.complete ? QString() : tr(" — elevation data missing on the way")));
    }
    if (set.paths.empty())
        m_chart->clear();
    m_path_layer->setPaths(std::move(lines));
    m_map->update();
    if (m_plane_controller)
        m_plane_controller->setPaths(appcore::shownPaths(set));
    saveSettings();
}

void MainWindow::onPlanes(const appcore::PlaneSnapshot &snapshot)
{
    if (!m_have_paths)
        return; // refreshIdlePlanes shows them
    std::vector<ShownPlane> planes;
    planes.reserve(snapshot.planes.size());
    for (const auto &a : snapshot.planes)
        planes.push_back({.plane = a.info.plane, .score = a.info});
    std::vector<gui::PlaneMarker> chart;
    chart.reserve(snapshot.chart.size());
    for (const auto &c : snapshot.chart)
        chart.push_back({.label = QString::fromStdString(c.call),
                         .dist_km = c.dist_km,
                         .alt_m = c.alt_m,
                         .above_min_h = c.above_min_h});
    m_chart->setPlanes(chart);
    showPlanes(std::move(planes));
}

void MainWindow::refreshIdlePlanes()
{
    if (m_have_paths)
        return;
    // no path: every plane the feed reports, unscored (an in-memory read)
    std::vector<ShownPlane> planes;
    for (auto &p : m_plane_cache->getAll(Clock::now()))
        planes.push_back({.plane = std::move(p), .score = std::nullopt});
    showPlanes(std::move(planes));
}

void MainWindow::showPlanes(std::vector<ShownPlane> planes)
{
    // best first: by potential, then nearest the path; unscored by altitude
    std::ranges::sort(planes, [](const ShownPlane &a, const ShownPlane &b) {
        const int pa = a.score ? a.score->potential : -1;
        const int pb = b.score ? b.score->potential : -1;
        if (pa != pb)
            return pa > pb;
        if (a.score && b.score)
            return a.score->qrb_km < b.score->qrb_km;
        return a.plane.alt_m > b.plane.alt_m;
    });
    const auto headings = m_plane_cache->headings();
    std::vector<gui::PlaneLayer::Plane> marks;
    marks.reserve(planes.size());
    m_planes_table->setRowCount(static_cast<int>(planes.size()));
    const auto right = Qt::AlignRight | Qt::AlignVCenter;
    int row = 0;
    for (const auto &sp : planes) {
        const PlaneInfo &p = sp.plane;
        const int potential = sp.score ? sp.score->potential : 0;
        // the direction between the last two reports; the feed's track until then
        const auto h = headings.find(p.hex);
        marks.push_back({.position = p.position,
                         .heading_deg = h != headings.end() ? h->second : p.track_deg,
                         .label = planeLabel(p),
                         .color = gui::PlaneLayer::altitudeColor(p.alt_m),
                         .halo = potential > 0 ? potentialColor(potential) : QColor()});
        m_planes_table->setItem(row, 0, cell(QString::fromStdString(p.call.empty() ? p.hex : p.call)));
        m_planes_table->setItem(row, 1, cell(QString::fromStdString(p.type)));
        m_planes_table->setItem(row, 2, cell(QString::number(std::lround(p.alt_m)), right));
        if (sp.score) {
            auto *pot = cell(QString::number(potential), right);
            pot->setForeground(potentialColor(potential));
            m_planes_table->setItem(row, 3, pot);
            m_planes_table->setItem(row, 4, cell(QString::number(sp.score->qrb_km, 'f', 1), right));
            m_planes_table->setItem(
                row, 5, cell(sp.score->minutes ? QString::number(*sp.score->minutes) : QString(), right));
        } else {
            for (int col = 3; col < 6; ++col)
                m_planes_table->setItem(row, col, cell({}));
        }
        ++row;
    }
    m_shown = std::move(planes);
    m_plane_layer->setPlanes(std::move(marks));
    m_map->update();
}

void MainWindow::showPlaneInfo(const ShownPlane &sp, QPoint global_pos)
{
    const PlaneInfo &p = sp.plane;
    const auto text = [](const std::string &v) { return QString::fromStdString(v).toHtmlEscaped(); };
    QString html = QStringLiteral("<b>%1</b>").arg(p.call.empty() ? text(p.hex) : text(p.call));
    QStringList rows;
    const auto add = [&rows](const QString &k, const QString &v) {
        if (!v.isEmpty())
            rows << QStringLiteral("<tr><td>%1</td><td>%2</td></tr>").arg(k, v);
    };
    add(tr("ICAO hex"), text(p.hex));
    add(tr("Registration"), text(p.reg));
    QString type = text(p.type);
    if (!p.manufacturer.empty() || !p.model.empty())
        type += QStringLiteral(" (%1 %2)")
                    .arg(text(p.manufacturer), text(p.model))
                    .replace(QStringLiteral("( "), QStringLiteral("("));
    add(tr("Type"), type.trimmed());
    add(tr("Altitude"), tr("%1 m (%2 ft)").arg(std::lround(p.alt_m)).arg(std::lround(p.alt_m / 0.3048)));
    add(tr("Speed"),
        tr("%1 km/h (%2 kt)").arg(std::lround(p.speed_mps * 3.6)).arg(std::lround(p.speed_mps / 0.514444)));
    add(tr("Track"), tr("%1°").arg(std::lround(p.track_deg)));
    if (p.vspeed_mps)
        add(tr("Vertical speed"), tr("%1 m/min").arg(std::lround(*p.vspeed_mps * 60.0)));
    if (!p.from.empty() || !p.to.empty())
        add(tr("Route"), QStringLiteral("%1 → %2").arg(text(p.from), text(p.to)));
    if (sp.score) {
        const auto &n = *sp.score;
        add(tr("Potential"), QStringLiteral("<span style=\"color:%1\"><b>%2</b></span>")
                                 .arg(potentialColor(n.potential).name())
                                 .arg(n.potential));
        add(tr("To the path"), tr("%1 km").arg(n.qrb_km, 0, 'f', 1));
        add(tr("Needed altitude"), tr("%1 m").arg(std::lround(n.min_h_m)));
        if (n.minutes)
            add(tr("Crossing in"), tr("%n minute(s)", nullptr, *n.minutes));
        add(tr("Elevation from me / DX"), QStringLiteral("%1° / %2°")
                                              .arg(n.eps1_rad * 180.0 / std::numbers::pi, 0, 'f', 1)
                                              .arg(n.eps2_rad * 180.0 / std::numbers::pi, 0, 'f', 1));
    }
    html += QStringLiteral("<table cellspacing=\"2\">%1</table>").arg(rows.join(QString()));

    // a small popup that closes when the user clicks elsewhere
    auto *popup = new QLabel(html, this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setTextFormat(Qt::RichText);
    popup->setFrameShape(QFrame::StyledPanel);
    popup->setMargin(8);
    popup->adjustSize();
    popup->move(global_pos + QPoint(14, 14));
    popup->show();
}

void MainWindow::downloadVisibleArea()
{
    const auto v = m_map->viewport();
    const geo::GeoPoint tl = v.toGeo({0.0, 0.0});
    const geo::GeoPoint br = v.toGeo({v.size().width(), v.size().height()});
    const geo::GeoRect area{.min_lat_deg = std::max(-90.0, br.lat_deg),
                            .min_lon_deg = tl.lon_deg,
                            .max_lat_deg = std::min(90.0, tl.lat_deg),
                            .max_lon_deg = br.lon_deg};
    const double tiles = std::ceil(area.max_lat_deg - area.min_lat_deg) *
                         std::ceil(std::fmod(area.max_lon_deg - area.min_lon_deg + 360.0, 360.0));
    if (tiles > 400) {
        QMessageBox::information(this, tr("Elevation"),
                                 tr("The visible area covers about %1 one-degree tiles. Zoom in to at most "
                                    "400 tiles (about 20° × 20°) and try again.")
                                     .arg(tiles, 0, 'f', 0));
        return;
    }
    downloadElevation(area);
}

geo::GeoPoint MainWindow::stationCentre() const
{
    if (const auto c = maidenhead::toLatLon(m_my_loc->text().trimmed().toStdString()))
        return *c;
    return m_map->viewport().center();
}

void MainWindow::downloadElevation(const geo::GeoRect &area)
{
    if (m_download.joinable()) {
        statusBar()->showMessage(tr("An elevation download is already running."), 5000);
        return;
    }
    const auto model = el::model::parse(m_settings.elevation_model.toStdString()).value_or(el::Model::Glo90);
    const std::filesystem::path root = std::filesystem::path(m_paths.data.toStdString()) / "elevation";
    const geo::GeoPoint centre = stationCentre();

    // remembered until finished: closing the app resumes it on the next start
    m_settings.elevation_pending_area = area;
    saveSettings();
    m_download_cancelled = false;
    m_download_label->setText(tr("Elevation near my station:"));
    m_download_bar->setRange(0, 0);
    m_download_box->show();

    const QPointer<MainWindow> self(this);
    const QUrl mirror(m_settings.elevation_mirror_url);
    const auto post = [self](const auto &fn) {
        QMetaObject::invokeMethod(
            qApp,
            [self, fn] {
                if (self)
                    fn(*self);
            },
            Qt::QueuedConnection);
    };
    m_download = std::jthread([post, mirror, root, model, area, centre](const std::stop_token &stop) {
        const el::Downloader dl(mirror, root);
        const auto progress = [post](std::size_t done, std::size_t total) {
            post([done, total](MainWindow &w) {
                w.m_download_bar->setRange(0, static_cast<int>(total));
                w.m_download_bar->setValue(static_cast<int>(done));
            });
        };
        // 1. everything within 500 km of my station, nearest first
        auto near = dl.fetch(model, el::boxAround(centre, kNearRadiusKm), stop, progress, centre);
        if (!near) {
            post([msg = near.error().message](MainWindow &w) {
                w.downloadFinished(QObject::tr("Elevation download stopped: %1").arg(msg), false);
            });
            return;
        }
        post([](MainWindow &w) {
            // usable now: reopen the tiles and recompute the path
            w.openElevation();
            w.showPath();
            w.m_download_label->setText(QObject::tr("Elevation, rest of the area:"));
        });
        // 2. the rest of the area, nearest first; tiles from step 1 are skipped
        auto rest = dl.fetch(model, area, stop, progress, centre);
        if (!rest) {
            post([msg = rest.error().message](MainWindow &w) {
                w.downloadFinished(QObject::tr("Elevation download stopped: %1").arg(msg), false);
            });
            return;
        }
        const std::size_t failed = near->failures.size() + rest->failures.size();
        const QString text = QObject::tr("Elevation: %1 tiles downloaded (%2 MB), %3 failed")
                                 .arg(near->downloaded + rest->downloaded)
                                 .arg(static_cast<double>(near->bytes + rest->bytes) / 1e6, 0, 'f', 1)
                                 .arg(failed);
        post([text, failed](MainWindow &w) { w.downloadFinished(text, failed == 0); });
    });
}

void MainWindow::downloadFinished(const QString &text, bool done)
{
    if (m_download.joinable())
        m_download.join(); // the thread has finished: returns at once
    m_download_box->hide();
    statusBar()->showMessage(text, 20'000);
    // keep an interrupted download for the next start, unless the user stopped it
    if (done || m_download_cancelled) {
        m_settings.elevation_pending_area.reset();
        saveSettings();
    }
    openElevation();
    showPath();
}

void MainWindow::showOptions()
{
    gui::OptionsDialog dlg(m_settings, *m_secrets, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const Settings before = m_settings;
    m_settings = dlg.settings();
    gui::applySecretChanges(*m_secrets, dlg.secretChanges());
    saveSettings();
    if (m_settings.elevation_model != before.elevation_model ||
        m_settings.elevation_mirror_url != before.elevation_mirror_url ||
        m_settings.best_case_elevation != before.best_case_elevation)
        openElevation();
    applyMapProvider(m_settings.map_provider);
    showPath();
}

void MainWindow::firstRunIfNeeded()
{
    if (m_settings.my_call.isEmpty() || m_settings.my_loc.isEmpty())
        runWizard();
}

void MainWindow::runWizard()
{
    const planefeeds::ReadsbFeed receiver;
    gui::FirstRunWizard wizard(m_settings, {gui::FeedDescriptor::from(receiver)}, m_settings.accepted_terms,
                               this);
    if (wizard.exec() != QDialog::Accepted)
        return;
    const auto c = wizard.choices();
    m_settings = wizard.settings();
    m_settings.my_call = c.call;
    m_settings.my_loc = c.locator;
    m_settings.map_provider = c.map_provider.isEmpty() ? QStringLiteral("osm") : c.map_provider;
    if (c.feed_accepted)
        m_settings.accepted_terms.push_back(c.feed_accepted->key());
    gui::applySecretChanges(*m_secrets, wizard.secretChanges());
    loadFields();
    saveSettings();
    applyMapProvider(m_settings.map_provider);
    if (c.feed)
        setFeedUrl();
    if (c.download_elevation)
        downloadElevation(c.area);
    else
        openElevation();
}

void MainWindow::setFeedUrl()
{
    bool ok = false;
    const QString url = QInputDialog::getText(
        this, tr("Own receiver"),
        tr("URL of your readsb, dump1090 or tar1090 receiver, e.g. http://192.168.1.10/dump1090\n"
           "(leave empty for no plane feed):"),
        QLineEdit::Normal, m_settings.feed_url, &ok);
    if (!ok)
        return;
    const QUrl u(url.trimmed());
    if (!url.trimmed().isEmpty() &&
        (!u.isValid() || (u.scheme() != u"http" && u.scheme() != u"https") || u.host().isEmpty())) {
        QMessageBox::warning(this, tr("Own receiver"), tr("Enter an http:// or https:// URL."));
        return;
    }
    m_settings.feed_url = url.trimmed();
    saveSettings();
    restartFeed();
}

void MainWindow::showAbout()
{
    gui::AboutDialog dlg(this);
    dlg.exec();
}

} // namespace jetsked::app
