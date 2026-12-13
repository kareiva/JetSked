// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The first-run wizard: welcome and licence, the user's station, the
// elevation model and area to download, the map provider and a plane feed
// whose terms must be accepted. Rewrite of AirScout/FirstRunWizard.cs
// without upstream's registration and without any upload (docs/privacy.md).
//
// The wizard only collects choices. The caller stores them and starts the
// elevation download (elevation::Downloader::fetch with model() and area())
// on a worker thread.

#include "jetsked/core/geo.h"
#include "jetsked/core/settings.h"
#include "jetsked/elevation/model.h"
#include "jetsked/gui/disclaimer_dialog.h"
#include "jetsked/gui/secret_store.h"

#include <QString>
#include <QStringList>
#include <QWizard>

#include <cstdint>
#include <optional>
#include <vector>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QRadioButton;
QT_END_NAMESPACE

namespace jetsked::gui {

struct FirstRunChoices {
    QString call;    ///< upper case, valid
    QString locator; ///< upper case, valid, 6–10 characters
    elevation::Model model = elevation::Model::Glo90;
    geo::GeoRect area;                  ///< elevation download area; west > east crosses the antimeridian
    bool download_elevation = true;     ///< start the download after the wizard
    QString map_provider;               ///< maps::TileProvider::key
    std::optional<FeedDescriptor> feed; ///< nullopt: no plane feed for now
    std::optional<DisclaimerAcceptance> feed_accepted; ///< set when the feed has terms
};

class FirstRunWizard : public QWizard {
    Q_OBJECT
public:
    enum PageId : std::uint8_t { WelcomePage, StationPage, ElevationPage, MapPage, FeedPage, FinishPage };

    /// \p feeds: the plane feeds to offer. \p accepted_terms: keys
    /// (DisclaimerAcceptance::key) of terms the user accepted before.
    FirstRunWizard(Settings settings, std::vector<FeedDescriptor> feeds, QStringList accepted_terms = {},
                   QWidget *parent = nullptr);

    [[nodiscard]] FirstRunChoices choices() const;
    /// \p settings given to the constructor with the choices that have a
    /// setting applied (elevation model).
    [[nodiscard]] Settings settings() const;
    /// A Thunderforest key typed in on the map page.
    [[nodiscard]] SecretChanges secretChanges() const;

    /// The default download area around \p centre: about 1000 km each way
    /// (upstream's advice: 1000–2000 km around the station), clamped to the poles.
    [[nodiscard]] static geo::GeoRect defaultArea(const geo::GeoPoint &centre);

    // For tests.
    [[nodiscard]] QLineEdit *callEdit() const noexcept { return m_call; }
    [[nodiscard]] QLineEdit *locatorEdit() const noexcept { return m_loc; }
    [[nodiscard]] QRadioButton *modelButton(elevation::Model model) const;
    [[nodiscard]] QDoubleSpinBox *minLatBox() const noexcept { return m_min_lat; }
    [[nodiscard]] QDoubleSpinBox *maxLatBox() const noexcept { return m_max_lat; }
    [[nodiscard]] QDoubleSpinBox *minLonBox() const noexcept { return m_min_lon; }
    [[nodiscard]] QDoubleSpinBox *maxLonBox() const noexcept { return m_max_lon; }
    [[nodiscard]] QLabel *tileCountLabel() const noexcept { return m_tiles; }
    [[nodiscard]] QComboBox *mapCombo() const noexcept { return m_map; }
    [[nodiscard]] QLineEdit *mapKeyEdit() const noexcept { return m_map_key; }
    [[nodiscard]] QComboBox *feedCombo() const noexcept { return m_feed; }
    [[nodiscard]] QPlainTextEdit *disclaimerText() const noexcept { return m_disclaimer; }
    [[nodiscard]] QCheckBox *acceptTermsBox() const noexcept { return m_accept; }

protected:
    void initializePage(int id) override;

private:
    [[nodiscard]] bool stationComplete() const;
    [[nodiscard]] bool areaComplete() const;
    [[nodiscard]] bool mapComplete() const;
    [[nodiscard]] bool feedComplete() const;
    [[nodiscard]] geo::GeoRect currentArea() const;
    [[nodiscard]] const FeedDescriptor *currentFeed() const;
    void updateTiles();
    void updateMap();
    void updateFeed();
    void addPages();

    Settings m_settings;
    std::vector<FeedDescriptor> m_feeds;
    QStringList m_accepted_terms;
    QString m_area_for; ///< the locator the area was last centred on

    QLineEdit *m_call = nullptr;
    QLineEdit *m_loc = nullptr;
    QRadioButton *m_globe = nullptr;
    QRadioButton *m_glo90 = nullptr;
    QRadioButton *m_glo30 = nullptr;
    QDoubleSpinBox *m_min_lat = nullptr;
    QDoubleSpinBox *m_max_lat = nullptr;
    QDoubleSpinBox *m_min_lon = nullptr;
    QDoubleSpinBox *m_max_lon = nullptr;
    QLabel *m_tiles = nullptr;
    QCheckBox *m_download = nullptr;
    QComboBox *m_map = nullptr;
    QLabel *m_map_key_label = nullptr;
    QLineEdit *m_map_key = nullptr;
    QComboBox *m_feed = nullptr;
    QLabel *m_feed_info = nullptr;
    QPlainTextEdit *m_disclaimer = nullptr;
    QCheckBox *m_accept = nullptr;
    QLabel *m_summary = nullptr;
};

} // namespace jetsked::gui
