// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The main window: the stations and band in a tool bar, the slippy map with
// the locator grid, the path and the planes, the elevation chart and the
// plane list. It only shows results; path calculation (PathController),
// plane scoring (PlaneController), the plane feed (FeedRunner), map tiles
// (TileFetcher) and elevation downloads all run on their own threads.

#include "jetsked/aircraft/nearest_planes.h"
#include "jetsked/appcore/path_controller.h"
#include "jetsked/appcore/plane_controller.h"
#include "jetsked/core/paths.h"
#include "jetsked/core/settings.h"
#include "jetsked/elevation/tile_store.h"
#include "jetsked/gui/map_layers.h"
#include "jetsked/planefeeds/feed_runner.h"

#include <QMainWindow>
#include <QPointer>
#include <QThread>

#include <atomic>
#include <memory>
#include <thread>
#include <vector>

class QActionGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QToolButton;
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

    /// (Re)open the local elevation tiles and restart the path worker on them.
    void openElevation();
    void restartPathController();
    void restartFeed();
    void applyMapProvider(const QString &key);

    void showPath();
    void onPaths(const appcore::PathSet &set);
    void onPlanes(const appcore::PlaneSnapshot &snapshot);
    void refreshIdlePlanes();
    void onFeedStatus(const planefeeds::FeedStatus &status);

    /// Download \p area in the background: first everything within 500 km
    /// of my station (usable at once), then the rest, nearest first. Tiles
    /// already on disk are skipped; an unfinished area is resumed on the next start.
    void downloadElevation(const geo::GeoRect &area);
    void downloadFinished(const QString &text, bool done);
    /// My station's position, or the map centre if it has no valid locator.
    [[nodiscard]] geo::GeoPoint stationCentre() const;

    /// A plane on the map or in the list, with its score if a path is shown.
    struct ShownPlane {
        PlaneInfo plane;
        std::optional<aircraft::NearestPlane> score;
    };
    void showPlanes(std::vector<ShownPlane> planes);
    void showPlaneInfo(const ShownPlane &plane, QPoint global_pos);
    void downloadVisibleArea();
    void showOptions();
    void runWizard();
    void setFeedUrl();
    void showAbout();

    Paths m_paths;
    Settings m_settings;

    // widgets
    gui::SlippyMapWidget *m_map = nullptr;
    gui::ElevationChart *m_chart = nullptr;
    QTableWidget *m_planes_table = nullptr;
    QLineEdit *m_my_call = nullptr;
    QLineEdit *m_my_loc = nullptr;
    QLineEdit *m_dx_call = nullptr;
    QLineEdit *m_dx_loc = nullptr;
    QComboBox *m_band = nullptr;
    QActionGroup *m_provider_group = nullptr; ///< View ▸ Map
    QLabel *m_status_path = nullptr;
    QLabel *m_status_feed = nullptr;
    QLabel *m_status_elevation = nullptr;
    std::shared_ptr<gui::PathLayer> m_path_layer;
    std::shared_ptr<gui::PlaneLayer> m_plane_layer;
    std::shared_ptr<gui::LocatorGridLayer> m_grid_layer;

    // workers
    std::unique_ptr<gui::KeychainSecretStore> m_secrets;
    std::vector<std::unique_ptr<elevation::TileStore>> m_stores;
    std::unique_ptr<elevation::ElevationSource> m_elevation;
    std::shared_ptr<aircraft::PlaneCache> m_plane_cache;
    std::unique_ptr<planefeeds::FeedRunner> m_feed;
    std::unique_ptr<appcore::PathController> m_path_controller;
    std::unique_ptr<appcore::PlaneController> m_plane_controller;
    QThread m_tile_thread;
    maps::TileFetcher *m_tiles = nullptr; ///< lives in m_tile_thread
    QTimer *m_idle_planes = nullptr;      ///< planes on the map while no path is shown

    // elevation download (status bar: label, progress, cancel)
    std::jthread m_download;
    QWidget *m_download_box = nullptr;
    QLabel *m_download_label = nullptr;
    QProgressBar *m_download_bar = nullptr;
    bool m_download_cancelled = false; ///< by the user (not by closing the app)

    std::vector<ShownPlane> m_shown; ///< in the list's order

    std::uint64_t m_path_generation = 0;
    bool m_have_paths = false;
};

} // namespace jetsked::app
