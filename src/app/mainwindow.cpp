// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "mainwindow.h"

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/aircraft/plane_checker.h"
#include "jetsked/core/band.h"
#include "jetsked/core/band_settings.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/elevation/downloader.h"
#include "jetsked/elevation/model.h"
#include "jetsked/gui/about_dialog.h"
#include "jetsked/gui/disclaimer_dialog.h"
#include "jetsked/gui/elevation_chart.h"
#include "jetsked/gui/first_run_wizard.h"
#include "jetsked/gui/kst_chat_widget.h"
#include "jetsked/gui/options_dialog.h"
#include "jetsked/gui/rotator_controller.h"
#include "jetsked/gui/secret_store.h"
#include "jetsked/gui/slippy_map.h"
#include "jetsked/gui/tab_action.h"
#include "jetsked/gui/tile_decoder.h"
#include "jetsked/maps/provider.h"
#include "jetsked/maps/tile_cache.h"
#include "jetsked/maps/tile_fetcher.h"
#include "jetsked/planefeeds/adsblol_feed.h"
#include "jetsked/planefeeds/opensky_feed.h"
#include "jetsked/planefeeds/readsb_feed.h"
#include "jetsked/stations/station_db.h"
#include "jetsked/version.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCursor>
#include <QDateTime>
#include <QDockWidget>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolBar>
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
constexpr double kFeedRadiusKm = 500.0; ///< planes asked for around the station
constexpr std::chrono::minutes kPlaneTtl{5};
constexpr double kNearRadiusKm = 500.0; ///< downloaded first, around my station
constexpr double kClickRadiusPx = 16.0; ///< a click this close to a plane selects it

using gui::potentialColor;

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
    m_dx_history = appcore::DxHistory(m_settings.dx_history);

    buildUi();
    buildMenus();
    // rotor tracking through rotctld, in its own thread; the tool bar box and
    // the menu action are one switch (UX.md rule 3)
    m_rotator = new gui::RotatorController(this);
    m_rotator->applySettings(m_settings);
    m_rotator->bind(m_rotor_box, m_rotor_action);
    connect(m_rotator, &gui::RotatorController::message, this,
            [this](const QString &text) { statusBar()->showMessage(text, 10'000); });
    connect(m_tracking, &gui::PlaneTrackingController::updated, this, &MainWindow::updateRotatorPlane);
    loadFields();

    // ON4KST chat: the client in its own thread, the tab under the map
    m_kst = new net::kst::Client;
    m_kst->moveToThread(&m_chat_thread);
    connect(&m_chat_thread, &QThread::finished, m_kst, &QObject::deleteLater);
    connect(m_kst, &net::kst::Client::stateChanged, this,
            [this](net::kst::Client::State state, const QString &detail) {
                m_chat_state = state;
                m_chat->setState(state, detail);
            });
    connect(m_kst, &net::kst::Client::usersChanged, m_chat, &gui::KstChatWidget::setUsers);
    connect(m_kst, &net::kst::Client::messageReceived, m_chat, &gui::KstChatWidget::addMessage);
    connect(m_kst, &net::kst::Client::sendFailed, m_chat, &gui::KstChatWidget::addNotice);
    connect(m_chat, &gui::KstChatWidget::connectRequested, this, [this] { connectChat(); });
    connect(m_chat, &gui::KstChatWidget::disconnectRequested, m_kst, &net::kst::Client::stop);
    connect(m_chat, &gui::KstChatWidget::sendRequested, m_kst, &net::kst::Client::send);
    // a click on a participant makes them the DX station, like the history
    connect(m_chat, &gui::KstChatWidget::stationChosen, this,
            [this](const QString &call, const QString &loc) {
                m_dx_call->setText(call);
                m_dx_loc->setText(loc);
                recordDx();
                saveSettings();
                showPath();
            });
    m_chat_thread.setObjectName(QStringLiteral("jetsked-chat"));
    m_chat_thread.start();
    updateChatStation();

    // map tiles: fetched in their own thread, cached in maps.db3
    m_tiles = new maps::TileFetcher({.cache_file = maps::TileCache::defaultFile(m_paths.cache),
                                     .max_parallel = 2,
                                     .backoff = std::chrono::seconds{60}});
    m_tiles->moveToThread(&m_tile_thread);
    connect(&m_tile_thread, &QThread::finished, m_tiles, &QObject::deleteLater);
    connect(m_map, &gui::SlippyMapWidget::tilesWanted, m_tiles, &maps::TileFetcher::request);
    // decoded in the tile thread too; the GUI thread only paints
    auto *decoder = new gui::TileDecoder;
    decoder->moveToThread(&m_tile_thread);
    connect(&m_tile_thread, &QThread::finished, decoder, &QObject::deleteLater);
    connect(m_tiles, &maps::TileFetcher::tileReady, decoder, &gui::TileDecoder::decodeTile);
    connect(decoder, &gui::TileDecoder::tileDecoded, m_map, &gui::SlippyMapWidget::setTileImage);
    m_tile_thread.setObjectName(QStringLiteral("jetsked-tiles"));
    m_tile_thread.start();
    applyMapProvider(m_settings.map_provider);

    // the planes on the map and in the list: built on their own thread
    m_plane_view = std::make_unique<gui::PlaneViewWorker>(m_plane_cache);
    connect(m_plane_view.get(), &gui::PlaneViewWorker::viewReady, this, &MainWindow::showPlaneView);
    m_plane_view->start();

    openElevation();
    m_merge = new QTimer(this);
    m_merge->setInterval(1000);
    connect(m_merge, &QTimer::timeout, this, &MainWindow::mergeFeeds);
    m_merge->start();
    restartFeeds();
    if (m_settings.elevation_pending_area) {
        statusBar()->showMessage(tr("Resuming the elevation download…"), 5000);
        downloadElevation(*m_settings.elevation_pending_area);
    }

    showPath();
}

MainWindow::~MainWindow()
{
    m_download.request_stop();
    if (m_download.joinable())
        m_download.join();
    m_plane_controller.reset(); // feeds m_plane_view from its thread: stopped first
    m_plane_view.reset();
    m_path_controller.reset();
    m_feeds.clear();
    m_tile_thread.quit();
    m_tile_thread.wait();
    m_chat_thread.quit(); // the client is deleted with it and drops the connection
    m_chat_thread.wait();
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
    // the last entered values survive a restart: saved when edited (UX.md rule 7)
    for (const QLineEdit *e : {m_my_call, m_my_loc, m_dx_call, m_dx_loc})
        connect(e, &QLineEdit::editingFinished, this, &MainWindow::saveSettings);
    connect(m_my_loc, &QLineEdit::editingFinished, this, &MainWindow::refreshHistory); // distances
    connect(m_dx_loc, &QLineEdit::editingFinished, this, &MainWindow::recordDx);
    // clearing the DX call clears its locator (UX.md rule 8)
    connect(m_dx_call, &QLineEdit::textEdited, this, [this](const QString &text) {
        if (!text.trimmed().isEmpty() || m_dx_loc->text().isEmpty())
            return;
        m_dx_loc->clear();
        saveSettings();
        showPath();
    });
    bar->addSeparator();
    bar->addWidget(new QLabel(tr("Band "), this));
    m_band = new QComboBox(this);
    for (const Band b : bands::kAll)
        m_band->addItem(QString::fromLatin1(bands::label(b)), QString::fromLatin1(bands::enumName(b)));
    connect(m_band, &QComboBox::currentIndexChanged, this, &MainWindow::saveSettings);
    connect(m_band, &QComboBox::currentIndexChanged, this, &MainWindow::showPath);
    bar->addWidget(m_band);
    auto *show = new QPushButton(tr("Show path"), this);
    // an explicit "show" puts the station on top of the DX history, even
    // when only the call or the band changed since the locator was entered
    connect(show, &QPushButton::clicked, this, [this] {
        recordDx();
        showPath();
    });
    bar->addWidget(show);
    // rotor tracking: off at every start; the same switch as Planes ▸ Rotor tracking
    m_rotor_box = new QCheckBox(tr("&Rotor tracking"), this);
    bar->addWidget(m_rotor_box);

    // tracked plane, after Show path: direction and distance from my station,
    // and a Stop button. A tool bar shows or hides a widget through its action.
    m_track_box = new QWidget(this);
    auto *track_layout = new QHBoxLayout(m_track_box);
    track_layout->setContentsMargins(6, 0, 0, 0);
    m_status_track = new QLabel(m_track_box);
    m_status_track->setTextInteractionFlags(Qt::TextSelectableByMouse);
    // right-aligned in a width that fits the longest usual read-out, so the
    // Stop button stays put while the numbers change
    m_status_track->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_status_track->setMinimumWidth(m_status_track->fontMetrics().horizontalAdvance(
        tr("%1  az %2°  el %3°  %4 km")
            .arg(QStringLiteral("WWWW8888"), QStringLiteral("888.8"), QStringLiteral("-88.8"),
                 QStringLiteral("8888.8"))));
    auto *stop_track = new QPushButton(tr("Stop"), m_track_box);
    stop_track->setToolTip(tr("Stop tracking the plane"));
    // m_tracking is created further down, before any click can arrive
    connect(stop_track, &QPushButton::clicked, this, [this] { m_tracking->stop(); });
    track_layout->addWidget(m_status_track);
    track_layout->addWidget(stop_track);
    m_track_separator = bar->addSeparator();
    m_track_action = bar->addWidget(m_track_box);
    m_track_separator->setVisible(false);
    m_track_action->setVisible(false);

    // path charts in tabs, like AirScout: the propagation view (up to the
    // planes' altitudes, where terrain is a thin line) and the terrain view
    // zoomed to the ground with the line of sight
    m_chart_tabs = new QTabWidget(this);
    m_chart_tabs->setDocumentMode(true);
    m_chart = new gui::ElevationChart(m_chart_tabs);
    m_chart->setMinimumHeight(180);
    m_terrain_chart = new gui::ElevationChart(m_chart_tabs);
    m_terrain_chart->setView(gui::ElevationChart::View::Terrain);
    // mnemonics apart from the menu bar's (Alt+P is Planes, Alt+H is Help)
    m_chart_tabs->addTab(m_chart, tr("P&ath profile"));
    m_chart_tabs->addTab(m_terrain_chart, tr("&Terrain and line of sight"));
    m_chat = new gui::KstChatWidget(m_chart_tabs);
    m_chart_tabs->addTab(m_chat, tr("ON4&KST chat"));
    auto *chart_dock = new QDockWidget(tr("Path profile"), this);
    chart_dock->setObjectName(QStringLiteral("chart-dock"));
    // no title bar: the first tab carries the name; the dock still resizes
    // against the map, but cannot be closed or floated without its bar
    chart_dock->setTitleBarWidget(new QWidget(chart_dock));
    chart_dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    chart_dock->setWidget(m_chart_tabs);
    addDockWidget(Qt::BottomDockWidgetArea, chart_dock);

    // planes
    // a model over the worker's view: an update is one dataChanged, and only
    // the visible rows are formatted and measured (a QTableWidget refill with
    // ResizeToContents was quadratic: 100 planes took about 3 s per update)
    m_planes_model = new gui::PlaneTableModel(this);
    m_planes_table = new QTableView(this);
    m_planes_table->setModel(m_planes_model);
    m_planes_table->verticalHeader()->hide();
    m_planes_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_planes_table->horizontalHeader()->setResizeContentsPrecision(0); // visible rows only
    m_planes_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_planes_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_planes_table->setSortingEnabled(false);
    auto *planes_dock = new QDockWidget(tr("Planes"), this);
    planes_dock->setObjectName(QStringLiteral("planes-dock"));
    planes_dock->setWidget(m_planes_table);
    addDockWidget(Qt::RightDockWidgetArea, planes_dock);
    buildHistoryDock();

    // the tracked plane: a row in the list or a click on the map; the list
    // selection and the map's ring follow it
    m_tracking = new gui::PlaneTrackingController(m_plane_cache, m_planes_table, m_planes_model,
                                                  m_plane_layer, m_map, this);
    connect(m_tracking, &gui::PlaneTrackingController::updated, this, &MainWindow::showTrackValues);
    connect(m_tracking, &gui::PlaneTrackingController::trackingChanged, this, &MainWindow::onTrackingChanged);
    connect(m_tracking, &gui::PlaneTrackingController::lost, this, [this](const QString &name) {
        statusBar()->showMessage(
            tr("Lost %1: no position from the plane feeds — tracking stopped.").arg(name), 15'000);
    });

    m_status_path = new QLabel(this);
    m_status_feed = new QPushButton(this);
    connect(m_status_feed, &QPushButton::clicked, this, [this] { showOptionsAt(OptionsPage::Feeds); });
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
    auto *cancel = new QPushButton(tr("Stop"), m_download_box);
    cancel->setToolTip(tr("Stop the elevation download (tiles already downloaded are kept)"));
    connect(cancel, &QPushButton::clicked, this, [this] {
        m_download_cancelled = true;
        m_download.request_stop();
    });
    dl_layout->addWidget(m_download_label);
    dl_layout->addWidget(m_download_bar);
    dl_layout->addWidget(cancel);
    statusBar()->addPermanentWidget(m_download_box);
    m_download_box->hide();

    // double-click in the list: show the plane on the map
    connect(m_planes_table, &QTableView::doubleClicked, this, [this](const QModelIndex &index) {
        const ShownPlane *sp = m_planes_model->plane(index.row());
        if (!sp)
            return;
        const ShownPlane plane = *sp; // the view may change while the popup opens
        m_map->setCenter(plane.plane.position);
        showPlaneInfo(plane, m_map->mapToGlobal(m_map->rect().center()));
    });

    // Escape closes the plane details; without them, on the map or in the
    // plane list, it stops tracking. The details also close when the map moves.
    auto *esc = new QShortcut(QKeySequence(Qt::Key_Escape), m_map, this, [this] {
        if (m_plane_info) {
            hidePlaneInfo();
            return;
        }
        const QWidget *f = QApplication::focusWidget();
        if (!f || f == m_map || f == m_planes_table || m_planes_table->isAncestorOf(f))
            m_tracking->stop();
    });
    esc->setContext(Qt::WindowShortcut);
    connect(m_map, &gui::SlippyMapWidget::viewChanged, this, &MainWindow::hidePlaneInfo);

    // click on the map: a plane shows its details; elsewhere it sets the DX
    // locator (Shift: my locator)
    connect(m_map, &gui::SlippyMapWidget::clicked, this, [this](const geo::GeoPoint &g) {
        // a click closes the plane details; a click on the open details only closes them
        if (m_plane_info) {
            const bool on_info = m_plane_info->geometry().contains(m_map->mapFromGlobal(QCursor::pos()));
            hidePlaneInfo();
            if (on_info)
                return;
        }
        const auto view = m_map->viewport();
        const QPointF at = view.toScreen(g);
        // hit test against what is drawn now (a few hundred projections)
        const auto shown = m_shown;
        const ShownPlane *hit = nullptr;
        double best = kClickRadiusPx;
        for (const auto &sp : shown->planes) {
            const QPointF d = view.toScreen(sp.plane.position) - at;
            const double dist = std::hypot(d.x(), d.y());
            if (dist <= best) {
                best = dist;
                hit = &sp;
            }
        }
        if (hit) {
            // a click on a plane tracks it and shows its details; a click on
            // the tracked plane stops tracking
            const ShownPlane plane = *hit; // tracking may swap the view
            if (m_tracking->toggle(plane.plane.hex))
                showPlaneInfo(plane, QCursor::pos());
            return;
        }
        const auto loc = maidenhead::fromLatLon(g, true, 3);
        if (!loc)
            return;
        const bool mine = QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier);
        (mine ? m_my_loc : m_dx_loc)->setText(QString::fromStdString(*loc));
        if (!mine)
            m_dx_call->clear();
        saveSettings();
        if (mine)
            refreshHistory();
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
    gui::linkTabToAction(m_chart_tabs, 1, terrain);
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
    // the same switches as Settings ▸ Options ▸ Plane Feeds
    const std::array<std::pair<QString, QString>, 3> feeds{{{QStringLiteral("receiver"), tr("Own &receiver")},
                                                            {QStringLiteral("adsblol"), tr("&adsb.lol")},
                                                            {QStringLiteral("opensky"), tr("&OpenSky")}}};
    for (const auto &[key, label] : feeds) {
        QAction *a = planes->addAction(label);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, [this, key](bool on) { setFeedEnabled(key, on); });
        m_feed_actions.insert(key, a);
    }
    planes->addSeparator();
    planes->addAction(tr("Feed &settings…"), this, [this] { showOptionsAt(OptionsPage::Feeds); });
    planes->addSeparator();
    m_stop_tracking =
        planes->addAction(tr("Stop &tracking"), m_tracking, &gui::PlaneTrackingController::stop);
    m_stop_tracking->setEnabled(false);
    m_stop_tracking->setStatusTip(tr("Click a plane on the map or in the plane list to track it."));
    planes->addSeparator();
    m_rotor_action = planes->addAction(tr("Rotor trac&king"));
    m_rotor_action->setCheckable(true);
    planes->addAction(tr("Rotator settin&gs…"), this, [this] { showOptionsAt(OptionsPage::Hamlib); });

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
    refreshHistory();
    updateTrackStation();
}

void MainWindow::saveSettings()
{
    m_settings.my_call = m_my_call->text().trimmed().toUpper();
    m_settings.my_loc = m_my_loc->text().trimmed();
    m_settings.dx_call = m_dx_call->text().trimmed().toUpper();
    m_settings.dx_loc = m_dx_loc->text().trimmed();
    m_settings.band = m_band->currentData().toString();
    m_settings.dx_history = m_dx_history.entries();
    updateChatStation(); // my call or locator may have changed
    updateTrackStation();
    if (auto r = m_settings.save(m_paths.settingsFile()); !r)
        statusBar()->showMessage(r.error().message, 10'000);
}

void MainWindow::buildHistoryDock()
{
    // the DX stations entered, newest first, as upstream's V1.3.0.7 main window
    m_history_table = new QTableWidget(0, 5, this);
    m_history_table->setHorizontalHeaderLabels(
        {tr("Call"), tr("Locator"), tr("Band"), tr("Time (UTC)"), tr("Distance [km]")});
    m_history_table->verticalHeader()->hide();
    m_history_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_history_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_history_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_history_table->setSortingEnabled(false);
    m_history_table->setToolTip(tr("Click a station to show its path again"));
    // one click restores the station (UX.md rule 9); Enter as well
    connect(m_history_table, &QTableWidget::cellClicked, this, [this](int row, int) { restoreDx(row); });
    connect(m_history_table, &QTableWidget::itemActivated, this,
            [this](const QTableWidgetItem *item) { restoreDx(item->row()); });
    auto *remove = new QAction(tr("&Remove from history"), m_history_table);
    remove->setShortcut(QKeySequence::Delete);
    remove->setShortcutContext(Qt::WidgetShortcut);
    connect(remove, &QAction::triggered, this, &MainWindow::removeSelectedDx);
    m_history_table->addAction(remove);
    m_history_table->setContextMenuPolicy(Qt::ActionsContextMenu);

    auto *dock = new QDockWidget(tr("DX history"), this);
    dock->setObjectName(QStringLiteral("dx-history-dock"));
    dock->setWidget(m_history_table);
    addDockWidget(Qt::RightDockWidgetArea, dock);
}

void MainWindow::recordDx()
{
    const QString band = m_band->currentData().toString();
    if (!m_dx_history.record(m_dx_call->text(), m_dx_loc->text(), band, QDateTime::currentDateTimeUtc()))
        return; // no call (a clicked locator) or not valid yet
    saveSettings();
    // a click on the table moved the focus here: its rows must not move
    // under the mouse; restoreDx refreshes them afterwards
    if (QApplication::focusWidget() != m_history_table)
        refreshHistory();
}

void MainWindow::refreshHistory()
{
    m_history_shown = m_dx_history.entries();
    const QString my_loc = m_my_loc->text();
    m_history_table->setRowCount(static_cast<int>(m_history_shown.size()));
    for (std::size_t i = 0; i < m_history_shown.size(); ++i) {
        const DxHistoryEntry &e = m_history_shown[i];
        const auto row = static_cast<int>(i);
        const auto band = bands::parseEnumName(e.band.toStdString()).value_or(Band::None);
        const auto dist = appcore::DxHistory::distanceKm(my_loc, e);
        const QStringList cells{e.call, e.loc, QString::fromLatin1(bands::label(band)),
                                e.time_utc.toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                                dist ? QString::number(*dist, 'f', 0) : QString()};
        for (int col = 0; col < cells.size(); ++col) {
            auto *item = new QTableWidgetItem(cells.at(col));
            if (col == 4)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_history_table->setItem(row, col, item);
        }
    }
}

void MainWindow::restoreDx(int row)
{
    if (row < 0 || std::cmp_greater_equal(row, m_history_shown.size()))
        return;
    const DxHistoryEntry e = m_history_shown[static_cast<std::size_t>(row)];
    m_dx_call->setText(e.call);
    m_dx_loc->setText(e.loc);
    if (const int i = m_band->findData(e.band); i >= 0) {
        const QSignalBlocker block(m_band);
        m_band->setCurrentIndex(i);
    }
    saveSettings();
    showPath();
    // after the click is handled: shows an entry recorded by the click's focus change
    QTimer::singleShot(0, this, &MainWindow::refreshHistory);
}

void MainWindow::removeSelectedDx()
{
    bool changed = false;
    for (const QModelIndex &i : m_history_table->selectionModel()->selectedRows()) {
        if (std::cmp_greater_equal(i.row(), m_history_shown.size()))
            continue;
        const DxHistoryEntry &e = m_history_shown[static_cast<std::size_t>(i.row())];
        if (const auto at = m_dx_history.indexOf(e.call, e.loc))
            changed = m_dx_history.remove(*at) || changed;
    }
    if (!changed)
        return;
    saveSettings();
    refreshHistory();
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
        // the map and the list: straight to the view worker, without the GUI thread
        gui::PlaneViewWorker *view = m_plane_view.get();
        connect(
            m_plane_controller.get(), &appcore::PlaneController::planesUpdated, view,
            [view](const appcore::PlaneSnapshot &s) { view->setSnapshot(s); }, Qt::DirectConnection);
        m_plane_controller->start();
    }
}

namespace {

/// A feed instance for its name, version and terms (not started).
std::unique_ptr<planefeeds::IPlaneFeed> feedPrototype(const QString &key)
{
    if (key == u"adsblol")
        return std::make_unique<planefeeds::AdsbLolFeed>();
    if (key == u"opensky")
        return std::make_unique<planefeeds::OpenSkyFeed>(QString(), QString());
    return std::make_unique<planefeeds::ReadsbFeed>();
}

QString feedKeyOf(const gui::FeedDescriptor &d)
{
    for (const QString &key :
         {QStringLiteral("receiver"), QStringLiteral("adsblol"), QStringLiteral("opensky")})
        if (feedPrototype(key)->name() == d.name)
            return key;
    return {};
}

} // namespace

void MainWindow::restartFeeds(const std::optional<QString> &opensky_secret)
{
    ++m_feeds_generation;
    m_feeds.clear(); // stops their threads
    m_plane_cache->clear();
    m_feeds_centre = stationCentre();
    const std::uint64_t generation = m_feeds_generation;
    for (const QString &key : std::as_const(m_settings.feeds_enabled)) {
        if (key == u"opensky" && !opensky_secret) {
            // the secret comes from the keyring, asynchronously
            m_secrets->read(
                QString(gui::secret_keys::kOpenSkyClientSecret), this,
                [this, generation](const std::optional<QString> &secret, const QString & /*error*/) {
                    if (generation == m_feeds_generation)
                        startFeed(QStringLiteral("opensky"), secret.value_or(QString()), generation);
                });
            continue;
        }
        startFeed(key, key == u"opensky" ? opensky_secret.value_or(QString()) : QString(), generation);
    }
    syncFeedActions();
    updateFeedStatus();
}

void MainWindow::startFeed(const QString &key, const QString &secret, std::uint64_t generation)
{
    auto slot = std::make_unique<FeedSlot>();
    slot->key = key;
    std::unique_ptr<planefeeds::IPlaneFeed> feed;
    std::chrono::seconds every = kFeedInterval;
    double radius_km = kFeedRadiusKm;
    if (key == u"receiver") {
        slot->label = tr("Own receiver");
        if (m_settings.feed_url.isEmpty())
            slot->error = tr("no URL set");
        else
            feed = std::make_unique<planefeeds::ReadsbFeed>(QUrl(m_settings.feed_url));
    } else if (key == u"adsblol") {
        slot->label = QStringLiteral("adsb.lol");
        slot->credit = tr("adsb.lol (ODbL)");
        feed = std::make_unique<planefeeds::AdsbLolFeed>();
    } else if (key == u"opensky") {
        slot->label = QStringLiteral("OpenSky");
        slot->credit = tr("The OpenSky Network, https://opensky-network.org");
        if (m_settings.opensky_client_id.isEmpty() || secret.isEmpty()) {
            slot->error = tr("client ID or secret missing");
        } else {
            // the user's choice: fewer credits per request, fewer requests
            radius_km = m_settings.opensky_radius_km;
            every = std::chrono::seconds{m_settings.opensky_interval_s};
            feed = std::make_unique<planefeeds::OpenSkyFeed>(m_settings.opensky_client_id, secret,
                                                             planefeeds::OpenSkyEndpoints{}, radius_km);
        }
    } else {
        return;
    }
    if (feed) {
        const bool accepted =
            !gui::needsAcceptance(gui::FeedDescriptor::from(*feed), m_settings.accepted_terms);
        slot->runner = std::make_unique<planefeeds::FeedRunner>(std::move(feed), *slot->cache);
        const planefeeds::FeedArgs args{.area = elevation::boxAround(m_feeds_centre, radius_km),
                                        .my = m_feeds_centre,
                                        .min_alt_m = 0.0,
                                        .max_alt_m = aircraft::kMaxAltitudeM};
        const QPointer<MainWindow> self(this);
        auto r = slot->runner->start(args, every, accepted,
                                     [self, key, generation](const planefeeds::FeedStatus &st) {
                                         // called on the feed thread
                                         QMetaObject::invokeMethod(
                                             qApp,
                                             [self, key, generation, st] {
                                                 if (!self || generation != self->m_feeds_generation)
                                                     return;
                                                 for (const auto &f : self->m_feeds)
                                                     if (f->key == key)
                                                         f->status = st;
                                                 self->mergeFeeds();
                                                 self->updateFeedStatus();
                                             },
                                             Qt::QueuedConnection);
                                     });
        if (!r) {
            slot->error = r.error().message;
            slot->runner.reset();
        }
    }
    m_feeds.push_back(std::move(slot));
    updateFeedStatus();
}

void MainWindow::mergeFeeds()
{
    // the newest report of every plane, from any feed
    const auto cutoff = aircraft::PlaneCache::Clock::now() - kPlaneTtl;
    for (const auto &f : m_feeds) {
        f->cache->removeOlderThan(cutoff);
        const auto reports = f->cache->reports();
        m_plane_cache->insertOrUpdateIfNewer(reports);
    }
    m_plane_cache->removeOlderThan(cutoff);
    // the tracked plane follows the new positions (or is lost)
    m_tracking->update();
}

void MainWindow::updateFeedStatus()
{
    if (m_feeds.empty()) {
        m_status_feed->setText(tr("No plane feed — Planes menu"));
        m_status_feed->setToolTip(tr("Switch plane feeds on in the Planes menu."));
        return;
    }
    QStringList parts;
    QStringList tips;
    for (const auto &f : m_feeds) {
        if (!f->error.isEmpty()) {
            parts << tr("%1: off").arg(f->label);
            tips << tr("%1: %2").arg(f->label, f->error);
        } else if (!f->status) {
            parts << tr("%1: …").arg(f->label);
            tips << tr("%1: connecting").arg(f->label);
        } else if (!f->status->error.isEmpty()) {
            parts << tr("%1: error").arg(f->label);
            tips << tr("%1: %2").arg(f->label, f->status->error);
        } else {
            parts << tr("%1: %2").arg(f->label).arg(f->status->accepted);
            tips << tr("%1: %2 planes received, %3 usable; next poll in %4 s")
                        .arg(f->label)
                        .arg(f->status->received)
                        .arg(f->status->accepted)
                        .arg(f->status->next_poll.count());
        }
        if (!f->credit.isEmpty())
            tips << tr("   Data: %1").arg(f->credit);
    }
    m_status_feed->setText(parts.join(QStringLiteral(" · ")));
    tips << tr("Click for the feed settings.");
    m_status_feed->setToolTip(tips.join(u'\n'));
}

void MainWindow::syncFeedActions()
{
    for (auto it = m_feed_actions.cbegin(); it != m_feed_actions.cend(); ++it)
        it.value()->setChecked(m_settings.feeds_enabled.contains(it.key()));
}

QStringList MainWindow::acceptTerms(const QStringList &keys)
{
    QStringList ok;
    for (const QString &key : keys) {
        const auto desc = gui::FeedDescriptor::from(*feedPrototype(key));
        if (gui::needsAcceptance(desc, m_settings.accepted_terms)) {
            const auto a = gui::DisclaimerDialog::ask(desc, this);
            if (!a)
                continue;
            m_settings.accepted_terms.push_back(a->key());
        }
        ok.push_back(key);
    }
    return ok;
}

void MainWindow::setFeedEnabled(const QString &key, bool on)
{
    if (!on) {
        m_settings.feeds_enabled.removeAll(key);
        saveSettings();
        restartFeeds();
        return;
    }
    // missing settings: switch it on in the options, where they are entered
    if ((key == u"receiver" && m_settings.feed_url.isEmpty()) ||
        (key == u"opensky" && m_settings.opensky_client_id.isEmpty())) {
        syncFeedActions();
        showOptionsAt(OptionsPage::Feeds, key);
        return;
    }
    if (acceptTerms({key}).isEmpty()) {
        syncFeedActions();
        return;
    }
    if (!m_settings.feeds_enabled.contains(key))
        m_settings.feeds_enabled.push_back(key);
    saveSettings();
    restartFeeds();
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
    // online feeds ask for the planes around my station: follow it
    // re-centre after a fifth of the smallest radius in use
    const double radius_km = m_settings.feeds_enabled.contains(u"opensky")
                                 ? std::min(kFeedRadiusKm, static_cast<double>(m_settings.opensky_radius_km))
                                 : kFeedRadiusKm;
    if (geo::distanceKm(stationCentre(), m_feeds_centre) > radius_km / 5.0 &&
        std::ranges::any_of(m_settings.feeds_enabled, [](const QString &k) { return k != u"receiver"; }))
        restartFeeds();
    if (!m_path_controller)
        return;
    const QString my_call = m_my_call->text().trimmed().toUpper();
    const QString my_loc = m_my_loc->text().trimmed();
    const QString dx_loc = m_dx_loc->text().trimmed();
    QString dx_call = m_dx_call->text().trimmed().toUpper();
    if (!maidenhead::isValid(my_loc.toStdString()) || !maidenhead::isValid(dx_loc.toStdString())) {
        m_status_path->setText(tr("Enter my locator and a DX locator (or click the map) to show a path."));
        // e.g. the DX call was cleared: the old path is no longer shown
        m_path_generation = 0; // drops a calculation still under way (generations start at 1)
        m_have_paths = false;
        m_path_station.reset();
        updateTrackStation();
        updateRotatorDx();
        m_path_layer->setPaths({});
        m_chart->clear();
        m_terrain_chart->clear();
        m_map->update();
        if (m_plane_controller)
            m_plane_controller->setPaths({});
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
    m_requested_my_loc = my_loc;
    updateRotatorDx(); // at once; refined with the path's bearing when it arrives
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
    m_path_station.reset();
    if (!set.paths.empty()) {
        const auto &my = set.paths.front().result.my;
        m_path_station =
            PathStation{.my_loc = m_requested_my_loc,
                        .band = set.band,
                        .station = {.position = my.site.location.position, .height_asl_m = my.antennaAslM()},
                        .radius_km = set.paths.front().result.band_setting.effectiveRadiusKm()};
    }
    updateTrackStation();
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
        // the bearing the status bar shows, between the stations as the path placed them
        m_rotator->setDxBearing(v.bearing12_deg);
        const auto profile = profileOf(v, m_settings.planes_max_alt_m);
        const QString me = m_my_call->text().trimmed().toUpper();
        const QString dx = m_dx_call->text().trimmed().toUpper();
        for (auto *chart : {m_chart, m_terrain_chart}) {
            chart->setProfile(profile);
            chart->setStationLabels(me, dx);
        }
        m_status_path->setText(
            tr("%1 km, %2°%3")
                .arg(v.distance_km, 0, 'f', 1)
                .arg(v.bearing12_deg, 0, 'f', 1)
                .arg(v.result.complete
                         ? QString()
                         : tr(" — elevation data missing on the way (drawn as 0 m): Elevation ▸ Download")));
    }
    if (set.paths.empty()) {
        m_chart->clear();
        m_terrain_chart->clear();
    }
    m_path_layer->setPaths(std::move(lines));
    m_map->update();
    if (m_plane_controller)
        m_plane_controller->setPaths(appcore::shownPaths(set));
    saveSettings();
}

void MainWindow::onPlanes(const appcore::PlaneSnapshot &snapshot)
{
    if (!m_have_paths)
        return;
    std::vector<gui::PlaneMarker> chart;
    chart.reserve(snapshot.chart.size());
    for (const auto &c : snapshot.chart)
        chart.push_back({.label = QString::fromStdString(c.call),
                         .dist_km = c.dist_km,
                         .alt_m = c.alt_m,
                         .above_min_h = c.above_min_h});
    m_chart->setPlanes(chart);
}

void MainWindow::showPlaneView()
{
    auto view = m_plane_view->take();
    if (!view)
        return;
    // map marks and list rows, with the tracked plane's ring and row
    m_tracking->showView(view);
    m_shown = std::move(view);
}

void MainWindow::updateTrackStation()
{
    const QString loc = m_my_loc->text().trimmed();
    const Band band =
        bands::parseEnumName(m_band->currentData().toString().toStdString()).value_or(Band::B144M);
    if (m_path_station && m_path_station->band == band &&
        m_path_station->my_loc.compare(loc, Qt::CaseInsensitive) == 0) {
        m_tracking->tracker().setStation(m_path_station->station, m_path_station->radius_km);
        return;
    }
    // no path for this locator yet: the locator's centre, the band's default
    // antenna height over sea level (the ground elevation comes with the path)
    const auto centre = maidenhead::toLatLon(loc.toStdString());
    if (!centre) {
        m_tracking->tracker().setStation(std::nullopt, geo::kEarthRadiusKm);
        return;
    }
    const auto qrv = stations::defaultQrv(m_my_call->text().trimmed().toUpper().toStdString(),
                                          loc.toUpper().toStdString(), band);
    m_tracking->tracker().setStation(
        track::Station{.position = *centre, .height_asl_m = qrv.antenna_height_m},
        defaultBandSetting(band).effectiveRadiusKm());
}

void MainWindow::showTrackValues()
{
    const auto &t = m_tracking->tracker().current();
    if (!t)
        return;
    m_status_track->setText(gui::trackReadout(*t));
    m_track_box->setToolTip(gui::trackDetails(*t, m_tracking->tracker()));
    m_track_separator->setVisible(true);
    m_track_action->setVisible(true);
}

void MainWindow::onTrackingChanged(bool tracking)
{
    m_stop_tracking->setEnabled(tracking);
    hidePlaneInfo(); // the details of a plane no longer tracked (a map click reopens them)
    if (tracking)
        return;
    m_rotator->clearPlane(); // the antenna goes back to the DX station
    m_track_separator->setVisible(false);
    m_track_action->setVisible(false);
    m_status_track->clear();
}

void MainWindow::updateRotatorPlane()
{
    const auto &t = m_tracking->tracker().current();
    if (!t || !t->look)
        return; // my station is unknown: the antenna keeps its target
    m_rotator->setPlane(t->plane.hex, t->look->azimuth_deg, t->look->elevation_deg);
}

void MainWindow::updateRotatorDx()
{
    const auto my = maidenhead::toLatLon(m_my_loc->text().trimmed().toStdString());
    const auto dx = maidenhead::toLatLon(m_dx_loc->text().trimmed().toStdString());
    if (!my || !dx || geo::distanceKm(*my, *dx) < 0.001) {
        m_rotator->setDxBearing(std::nullopt);
        return;
    }
    m_rotator->setDxBearing(geo::bearingDeg(*my, *dx));
}

void MainWindow::hidePlaneInfo()
{
    if (m_plane_info)
        m_plane_info->deleteLater();
    m_plane_info = nullptr;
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

    // An overlay inside the map, not a Qt::Popup window: on Wayland a popup
    // holds an input grab, and a grab the compositor does not release froze
    // the window until it was moved. The next click on the map closes it.
    hidePlaneInfo();
    auto *info = new QLabel(html, m_map);
    info->setTextFormat(Qt::RichText);
    info->setWordWrap(false);
    info->setFrameShape(QFrame::StyledPanel);
    info->setMargin(8);
    info->setAutoFillBackground(true);
    info->setAttribute(Qt::WA_TransparentForMouseEvents); // clicks reach the map
    info->setFixedSize(info->sizeHint());
    QPoint at = m_map->mapFromGlobal(global_pos) + QPoint(14, 14);
    at.setX(std::clamp(at.x(), 0, std::max(0, m_map->width() - info->width())));
    at.setY(std::clamp(at.y(), 0, std::max(0, m_map->height() - info->height())));
    info->move(at);
    info->show();
    m_plane_info = info;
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
    showOptionsAt(OptionsPage::General);
}

void MainWindow::showOptionsAt(OptionsPage page, const QString &switch_on)
{
    Settings start = m_settings;
    if (!switch_on.isEmpty() && !start.feeds_enabled.contains(switch_on))
        start.feeds_enabled.push_back(switch_on);
    gui::OptionsDialog dlg(start, *m_secrets, this);
    if (page == OptionsPage::Feeds)
        dlg.showFeedsPage();
    else if (page == OptionsPage::Chat)
        dlg.showChatPage();
    else if (page == OptionsPage::Hamlib)
        dlg.showHamlibPage();
    if (dlg.exec() != QDialog::Accepted)
        return;
    const Settings before = m_settings;
    m_settings = dlg.settings();
    // feeds switched on here need their terms accepted, like in the menu
    const QStringList newly = [&] {
        QStringList n;
        for (const QString &k : std::as_const(m_settings.feeds_enabled))
            if (!before.feeds_enabled.contains(k))
                n.push_back(k);
        return n;
    }();
    const QStringList accepted = acceptTerms(newly);
    for (const QString &k : newly)
        if (!accepted.contains(k))
            m_settings.feeds_enabled.removeAll(k);
    const auto secrets = dlg.secretChanges();
    gui::applySecretChanges(*m_secrets, secrets);
    saveSettings();
    if (m_settings.elevation_model != before.elevation_model ||
        m_settings.elevation_mirror_url != before.elevation_mirror_url ||
        m_settings.best_case_elevation != before.best_case_elevation)
        openElevation();
    applyMapProvider(m_settings.map_provider);
    m_rotator->applySettings(m_settings);
    // the keyring write may not have finished yet: pass a new secret along
    restartFeeds(secrets.opensky_client_secret);
    updateChatStation();
    if (m_chat_connect_pending) // Connect asked for the login: use it now, without asking again
        connectChat(secrets.kst_password, false);
    else
        reconnectChatIfNeeded(before, secrets.kst_password);
    showPath();
}

void MainWindow::connectChat(const std::optional<QString> &password, bool ask)
{
    const auto askFor = [this, ask](const QString &what) {
        m_chat->addNotice(what);
        if (!ask)
            return;
        // from the event loop, not from inside a keyring callback: a modal
        // dialog there runs a nested loop under QtKeychain's job queue
        QTimer::singleShot(0, this, [this] {
            m_chat_connect_pending = true;
            showOptionsAt(OptionsPage::Chat); // connects when accepted
            m_chat_connect_pending = false;
        });
    };
    const QString call = m_settings.kst_call.isEmpty() ? m_settings.my_call : m_settings.kst_call;
    if (call.isEmpty()) {
        askFor(tr("Enter your ON4KST call and password in Options ▸ Chat."));
        return;
    }
    const auto start = [this, call, askFor](const QString &secret) {
        if (secret.isEmpty()) {
            askFor(tr("Enter your ON4KST password in Options ▸ Chat."));
            return;
        }
        net::kst::Client::Config c;
        c.host = m_settings.kst_host;
        c.port = m_settings.kst_port;
        c.call = call;
        c.password = secret;
        c.category = m_settings.kst_category;
        c.client_name = QStringLiteral("JetSked %1").arg(QString::fromLatin1(kVersion));
        QMetaObject::invokeMethod(m_kst, [kst = m_kst, c] { kst->start(c); });
    };
    if (password) {
        start(*password);
        return;
    }
    m_secrets->read(QString(gui::secret_keys::kKstPassword), this,
                    [this, start](const std::optional<QString> &value, const QString &error) {
                        if (!error.isEmpty())
                            m_chat->addNotice(tr("The desktop keyring is not available: %1").arg(error));
                        start(value.value_or(QString()));
                    });
}

void MainWindow::reconnectChatIfNeeded(const Settings &before, const std::optional<QString> &password)
{
    if (m_chat_state == net::kst::Client::State::Offline)
        return;
    const bool changed = password || before.kst_call != m_settings.kst_call ||
                         before.kst_category != m_settings.kst_category ||
                         before.kst_host != m_settings.kst_host || before.kst_port != m_settings.kst_port ||
                         (m_settings.kst_call.isEmpty() && before.my_call != m_settings.my_call);
    if (changed)
        connectChat(password);
}

void MainWindow::updateChatStation()
{
    if (!m_chat)
        return;
    m_chat->setStation(m_settings.kst_call.isEmpty() ? m_settings.my_call : m_settings.kst_call,
                       m_settings.my_loc);
    m_chat->setRoom(net::kst::categoryName(m_settings.kst_category));
}

void MainWindow::firstRunIfNeeded()
{
    if (m_settings.my_call.isEmpty() || m_settings.my_loc.isEmpty())
        runWizard();
}

void MainWindow::runWizard()
{
    std::vector<gui::FeedDescriptor> feeds;
    for (const QString &key :
         {QStringLiteral("receiver"), QStringLiteral("adsblol"), QStringLiteral("opensky")})
        feeds.push_back(gui::FeedDescriptor::from(*feedPrototype(key)));
    gui::FirstRunWizard wizard(m_settings, feeds, m_settings.accepted_terms, this);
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
    if (c.feed) {
        const QString key = feedKeyOf(*c.feed);
        if (!key.isEmpty() && !m_settings.feeds_enabled.contains(key))
            m_settings.feeds_enabled.push_back(key);
        saveSettings();
        const bool needs_input = (key == u"receiver" && m_settings.feed_url.isEmpty()) || key == u"opensky";
        if (needs_input)
            showOptionsAt(OptionsPage::Feeds); // the receiver URL, or the OpenSky client
        else
            restartFeeds();
    }
    if (c.download_elevation)
        downloadElevation(c.area);
    else
        openElevation();
}

void MainWindow::showAbout()
{
    gui::AboutDialog dlg(this);
    dlg.exec();
}

} // namespace jetsked::app
