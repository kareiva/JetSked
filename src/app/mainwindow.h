// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The main window: the stations and band in a tool bar, the slippy map with
// the locator grid, the path and the planes, the elevation chart and the
// plane list. It only shows results; path calculation (PathController),
// plane scoring (PlaneController), the plane feed (FeedRunner), map tiles
// (TileFetcher) and elevation downloads all run on their own threads.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/appcore/dx_history.h"
#include "jetsked/appcore/path_controller.h"
#include "jetsked/appcore/plane_controller.h"
#include "jetsked/core/band.h"
#include "jetsked/core/paths.h"
#include "jetsked/core/settings.h"
#include "jetsked/core/track.h"
#include "jetsked/elevation/tile_store.h"
#include "jetsked/gui/map_layers.h"
#include "jetsked/gui/plane_tracking.h"
#include "jetsked/gui/plane_view.h"
#include "jetsked/net/kst/client.h"
#include "jetsked/planefeeds/feed_runner.h"

#include <QMainWindow>
#include <QMap>
#include <QPointer>
#include <QThread>

#include <atomic>
#include <memory>
#include <thread>
#include <vector>

class QActionGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QAction;
class QTableView;
class QTableWidget;
class QTimer;

namespace jetsked::aircraft {
class PlaneCache;
}
namespace jetsked::maps {
class TileFetcher;
}
namespace jetsked::gui {
class ElevationChart;
class KeychainSecretStore;
class KstChatWidget;
class RotatorController;
class SlippyMapWidget;
} // namespace jetsked::gui

namespace jetsked::app {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    MainWindow(const MainWindow &) = delete;
    MainWindow &operator=(const MainWindow &) = delete;

    /// Show the first-run wizard if no own station is set yet.
    void firstRunIfNeeded();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi();
    void buildMenus();
    void loadFields();
    void saveSettings();

    /// DX history dock (UX.md rule 9).
    void buildHistoryDock();
    /// Record the DX call and locator in the tool bar, if both are valid.
    void recordDx();
    void refreshHistory();
    /// Put the history entry \p row into the tool bar and show its path.
    void restoreDx(int row);
    void removeSelectedDx();

    /// (Re)open the local elevation tiles and restart the path worker on them.
    void openElevation();
    void restartPathController();
    /// Stop every feed and start the switched-on ones again (Planes menu,
    /// Options, my station moved). Their planes are merged into one cache.
    void restartFeeds(const std::optional<QString> &opensky_secret = std::nullopt);
    void startFeed(const QString &key, const QString &secret, std::uint64_t generation);
    /// Switch a feed on or off from the Planes menu: asks for missing
    /// settings and for the feed's terms first.
    void setFeedEnabled(const QString &key, bool on);
    /// Ask for the terms of the feeds in \p keys not accepted yet; returns
    /// the keys whose terms are accepted (the others stay off).
    QStringList acceptTerms(const QStringList &keys);
    void mergeFeeds();
    void updateFeedStatus();
    void syncFeedActions();
    enum class OptionsPage : std::uint8_t { General, Feeds, Chat, Hamlib };
    void showOptionsAt(OptionsPage page, const QString &switch_on = {});

    /// ON4KST chat: connect with the login from Options and the keyring;
    /// \p password: a new one not yet in the keyring. If the call or the
    /// password is missing and \p ask, open Options on the Chat page and
    /// connect when it is accepted (UX.md rule 4).
    void connectChat(const std::optional<QString> &password = std::nullopt, bool ask = true);
    /// The chat client's settings changed in Options: reconnect if connected.
    void reconnectChatIfNeeded(const Settings &before, const std::optional<QString> &password);
    /// Own call and locator for the chat tab's highlights and distances.
    void updateChatStation();
    void applyMapProvider(const QString &key);

    void showPath();
    void onPaths(const appcore::PathSet &set);
    /// PlaneController's result on the GUI thread: only the chart's planes
    /// (the map and the list come from m_plane_view).
    void onPlanes(const appcore::PlaneSnapshot &snapshot);
    /// Swap in the plane view the worker has ready (cheap: no per-plane work).
    void showPlaneView();

    /// Download \p area in the background: first everything within 500 km
    /// of my station (usable at once), then the rest, nearest first. Tiles
    /// already on disk are skipped; an unfinished area is resumed on the next start.
    void downloadElevation(const geo::GeoRect &area);
    void downloadFinished(const QString &text, bool done);
    /// My station's position, or the map centre if it has no valid locator.
    [[nodiscard]] geo::GeoPoint stationCentre() const;

    /// A plane on the map or in the list, with its score if a path is shown.
    using ShownPlane = gui::ShownPlane;
    void showPlaneInfo(const ShownPlane &plane, QPoint global_pos);
    void hidePlaneInfo();
    /// The tracked plane: my station for its direction (from the shown path
    /// if it starts at my locator, else the locator's centre with the band's
    /// default antenna height over sea level).
    void updateTrackStation();
    /// The tracking read-out in the status bar.
    void showTrackValues();
    void onTrackingChanged(bool tracking);
    /// Rotor tracking: the tracked plane's look (new plane, or its new position).
    void updateRotatorPlane();
    /// Rotor tracking: the bearing from my locator to the DX locator (their
    /// centres), or none if either is invalid.
    void updateRotatorDx();
    void downloadVisibleArea();
    void showOptions();
    void runWizard();
    void showAbout();

    Paths m_paths;
    Settings m_settings;
    appcore::DxHistory m_dx_history; ///< saved as m_settings.dx_history

    // widgets
    gui::SlippyMapWidget *m_map = nullptr;
    gui::ElevationChart *m_chart = nullptr;         ///< propagation: heights up to the planes
    gui::ElevationChart *m_terrain_chart = nullptr; ///< zoomed to the terrain, second tab
    QTabWidget *m_chart_tabs = nullptr;
    QTableView *m_planes_table = nullptr;
    gui::PlaneTableModel *m_planes_model = nullptr;
    QTableWidget *m_history_table = nullptr;
    /// The rows of m_history_table; the history can be newer while a click
    /// on the table is handled (the DX locator field records on focus loss).
    std::vector<DxHistoryEntry> m_history_shown;
    QLineEdit *m_my_call = nullptr;
    QLineEdit *m_my_loc = nullptr;
    QLineEdit *m_dx_call = nullptr;
    QLineEdit *m_dx_loc = nullptr;
    QComboBox *m_band = nullptr;
    QActionGroup *m_provider_group = nullptr; ///< View ▸ Map
    QLabel *m_status_path = nullptr;
    QPointer<QLabel> m_plane_info;        ///< plane details overlay on the map
    QPushButton *m_status_feed = nullptr; ///< per-feed counts; opens the feed options
    QLabel *m_status_elevation = nullptr;
    QWidget *m_track_box = nullptr;       ///< tracked plane read-out and its Stop button
    QAction *m_track_action = nullptr;    ///< m_track_box in the path tool bar
    QAction *m_track_separator = nullptr; ///< separator before it
    QLabel *m_status_track = nullptr;
    QAction *m_stop_tracking = nullptr; ///< Planes ▸ Stop tracking
    QCheckBox *m_rotor_box = nullptr;   ///< "Rotor tracking" in the path tool bar
    QAction *m_rotor_action = nullptr;  ///< Planes ▸ Rotor tracking, the same switch
    gui::RotatorController *m_rotator = nullptr;
    gui::PlaneTrackingController *m_tracking = nullptr;
    /// My station as the shown path resolved it (ground elevation + antenna,
    /// effective radius), for the locator and band it was calculated for.
    struct PathStation {
        QString my_loc;
        Band band = Band::None;
        track::Station station;
        double radius_km = 0.0;
    };
    std::optional<PathStation> m_path_station;
    QString m_requested_my_loc; ///< my locator of the path being calculated
    std::shared_ptr<gui::PathLayer> m_path_layer;
    std::shared_ptr<gui::PlaneLayer> m_plane_layer;
    std::shared_ptr<gui::LocatorGridLayer> m_grid_layer;

    // workers
    std::unique_ptr<gui::KeychainSecretStore> m_secrets;
    std::vector<std::unique_ptr<elevation::TileStore>> m_stores;
    std::unique_ptr<elevation::ElevationSource> m_elevation;
    std::shared_ptr<aircraft::PlaneCache> m_plane_cache;
    /// One switched-on feed: its own plane cache (so switching it off removes
    /// exactly its planes) and its worker.
    struct FeedSlot {
        QString key;
        QString label;
        QString credit; ///< attribution shown with its count
        std::shared_ptr<aircraft::PlaneCache> cache = std::make_shared<aircraft::PlaneCache>();
        std::unique_ptr<planefeeds::FeedRunner> runner; ///< after cache: stopped first
        std::optional<planefeeds::FeedStatus> status;
        QString error; ///< could not start
    };
    std::vector<std::unique_ptr<FeedSlot>> m_feeds;
    std::uint64_t m_feeds_generation = 0; ///< drops keyring answers for older restarts
    geo::GeoPoint m_feeds_centre{};
    QMap<QString, QAction *> m_feed_actions; ///< Planes menu switches by key
    QTimer *m_merge = nullptr;
    std::unique_ptr<appcore::PathController> m_path_controller;
    std::unique_ptr<appcore::PlaneController> m_plane_controller;
    QThread m_tile_thread;
    QThread m_chat_thread;
    net::kst::Client *m_kst = nullptr; ///< lives in m_chat_thread
    gui::KstChatWidget *m_chat = nullptr;
    net::kst::Client::State m_chat_state = net::kst::Client::State::Offline;
    bool m_chat_connect_pending = false;  ///< Options was opened by Connect
    maps::TileFetcher *m_tiles = nullptr; ///< lives in m_tile_thread
    /// Builds what the map and the plane list show, on its own thread; fed
    /// by m_plane_controller (directly, from its thread), so stopped after it.
    std::unique_ptr<gui::PlaneViewWorker> m_plane_view;

    // elevation download (status bar: label, progress, cancel)
    std::jthread m_download;
    QWidget *m_download_box = nullptr;
    QLabel *m_download_label = nullptr;
    QProgressBar *m_download_bar = nullptr;
    bool m_download_cancelled = false; ///< by the user (not by closing the app)

    /// What the map and the list show now (the list's order); clicks hit-test it.
    std::shared_ptr<const gui::PlaneView> m_shown = std::make_shared<const gui::PlaneView>();

    std::uint64_t m_path_generation = 0;
    bool m_have_paths = false;
};

} // namespace jetsked::app
