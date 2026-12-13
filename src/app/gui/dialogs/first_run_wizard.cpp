// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/first_run_wizard.h"

#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/elevation/downloader.h"
#include "jetsked/maps/provider.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>
#include <QWizardPage>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <utility>

namespace jetsked::gui {

namespace {

/// A wizard page whose Next/Finish button follows a predicate.
class CheckedPage final : public QWizardPage {
public:
    explicit CheckedPage(std::function<bool()> complete = {}) : m_complete(std::move(complete)) {}
    [[nodiscard]] bool isComplete() const override { return m_complete ? m_complete() : true; }
    void changed() { Q_EMIT completeChanged(); }

private:
    std::function<bool()> m_complete;
};

QLabel *text(const QString &s, QWidget *parent, Qt::TextFormat format = Qt::PlainText)
{
    auto *l = new QLabel(s, parent);
    l->setWordWrap(true);
    l->setTextFormat(format);
    return l;
}

QDoubleSpinBox *degreeBox(double limit, QWidget *parent)
{
    auto *b = new QDoubleSpinBox(parent);
    b->setRange(-limit, limit);
    b->setDecimals(0);
    b->setSuffix(QStringLiteral("°"));
    return b;
}

std::string upper(const QLineEdit *e)
{
    return e->text().trimmed().toUpper().toStdString();
}

double wrapLon(double lon)
{
    while (lon < -180.0)
        lon += 360.0;
    while (lon > 180.0)
        lon -= 360.0;
    return lon;
}

} // namespace

geo::GeoRect FirstRunWizard::defaultArea(const geo::GeoPoint &centre)
{
    constexpr double kLatSpan = 9.0; // ≈ 1000 km
    const double coslat = std::cos(centre.lat_deg * std::numbers::pi / 180.0);
    const double lon_span = coslat > 0.15 ? std::min(kLatSpan / coslat, 60.0) : 60.0;
    return geo::GeoRect{.min_lat_deg = std::max(-90.0, std::floor(centre.lat_deg - kLatSpan)),
                        .min_lon_deg = wrapLon(std::floor(centre.lon_deg - lon_span)),
                        .max_lat_deg = std::min(90.0, std::ceil(centre.lat_deg + kLatSpan)),
                        .max_lon_deg = wrapLon(std::ceil(centre.lon_deg + lon_span))};
}

FirstRunWizard::FirstRunWizard(Settings settings, std::vector<FeedDescriptor> feeds,
                               QStringList accepted_terms, QWidget *parent)
    : QWizard(parent), m_settings(std::move(settings)), m_feeds(std::move(feeds)),
      m_accepted_terms(std::move(accepted_terms))
{
    setWindowTitle(tr("Welcome to JetSked"));
    setLocale(QLocale::c()); // numbers in the C locale (AGENTS.md §2)
    setOption(QWizard::NoBackButtonOnStartPage);
    addPages();
}

void FirstRunWizard::addPages()
{
    // --- welcome and licence ------------------------------------------------
    auto *welcome = new CheckedPage;
    welcome->setTitle(tr("Welcome to JetSked"));
    auto *wl = new QVBoxLayout(welcome);
    wl->addWidget(text(tr("JetSked predicts aircraft-scatter propagation for VHF, UHF and microwave amateur "
                          "radio: it shows which planes can reflect your signal to a distant station."),
                       welcome));
    wl->addWidget(text(tr("<p>JetSked is free software under the GNU General Public License, version 3 only, "
                          "and comes with ABSOLUTELY NO WARRANTY. It is a modified, rewritten version of "
                          "<a href=\"https://github.com/dl2alf/AirScout\">AirScout</a> by DL2ALF.</p>"),
                       welcome, Qt::RichText));
    wl->addWidget(text(tr("JetSked does not register you anywhere and sends your callsign and position to "
                          "no one. It only downloads elevation tiles, map tiles and plane positions, and "
                          "only from the services you choose in the next steps."),
                       welcome));
    wl->addStretch(1);
    setPage(WelcomePage, welcome);

    // --- my station -----------------------------------------------------------
    auto *station = new CheckedPage([this] { return stationComplete(); });
    station->setTitle(tr("Your Station"));
    station->setSubTitle(tr("Your callsign and Maidenhead locator. They stay on this computer."));
    auto *sf = new QFormLayout(station);
    m_call = new QLineEdit(station);
    m_call->setValidator(
        new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9/]{0,20}")), m_call));
    sf->addRow(tr("&Callsign:"), m_call);
    m_loc = new QLineEdit(station);
    m_loc->setValidator(
        new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9]{0,10}")), m_loc));
    m_loc->setPlaceholderText(tr("6 to 10 characters, e.g. KO24PR"));
    sf->addRow(tr("&Locator:"), m_loc);
    connect(m_call, &QLineEdit::textChanged, station, &CheckedPage::changed);
    connect(m_loc, &QLineEdit::textChanged, station, &CheckedPage::changed);
    setPage(StationPage, station);

    // --- elevation ------------------------------------------------------------
    auto *elev = new CheckedPage([this] { return areaComplete(); });
    elev->setTitle(tr("Elevation Data"));
    elev->setSubTitle(tr("Terrain data is needed to compute paths and horizons. It is downloaded from the "
                         "JetSked elevation mirror."));
    auto *el = new QVBoxLayout(elev);
    m_globe = new QRadioButton(tr("&GLOBE, about 1 km: small and quick to download"), elev);
    m_glo90 = new QRadioButton(tr("Copernicus GLO-&90, about 90 m: recommended"), elev);
    m_glo30 = new QRadioButton(tr("Copernicus GLO-&30, about 30 m: most detail, large downloads"), elev);
    el->addWidget(m_globe);
    el->addWidget(m_glo90);
    el->addWidget(m_glo30);
    const auto model = elevation::model::parse(m_settings.elevation_model.toStdString());
    if (auto *b = modelButton(model.value_or(elevation::Model::Glo90)))
        b->setChecked(true);
    el->addWidget(text(tr("Area to download. Cover about 1000 to 2000 km around your station; larger areas "
                          "with the finer models use a lot of disk space."),
                       elev));
    auto *grid = new QGridLayout;
    m_min_lat = degreeBox(90.0, elev);
    m_max_lat = degreeBox(90.0, elev);
    m_min_lon = degreeBox(180.0, elev);
    m_max_lon = degreeBox(180.0, elev);
    grid->addWidget(new QLabel(tr("South:"), elev), 0, 0);
    grid->addWidget(m_min_lat, 0, 1);
    grid->addWidget(new QLabel(tr("North:"), elev), 0, 2);
    grid->addWidget(m_max_lat, 0, 3);
    grid->addWidget(new QLabel(tr("West:"), elev), 1, 0);
    grid->addWidget(m_min_lon, 1, 1);
    grid->addWidget(new QLabel(tr("East:"), elev), 1, 2);
    grid->addWidget(m_max_lon, 1, 3);
    el->addLayout(grid);
    m_tiles = text({}, elev);
    el->addWidget(m_tiles);
    m_download = new QCheckBox(tr("&Download the elevation data when the wizard finishes"), elev);
    m_download->setChecked(true);
    el->addWidget(m_download);
    el->addStretch(1);
    for (const QDoubleSpinBox *b : {m_min_lat, m_max_lat, m_min_lon, m_max_lon})
        connect(b, &QDoubleSpinBox::valueChanged, elev, [this, elev] {
            updateTiles();
            elev->changed();
        });
    setPage(ElevationPage, elev);

    // --- map --------------------------------------------------------------------
    auto *map = new CheckedPage([this] { return mapComplete(); });
    map->setTitle(tr("Map"));
    map->setSubTitle(tr("Where the background map comes from. Map tiles are fetched only for the area "
                        "you look at."));
    auto *mf = new QFormLayout(map);
    m_map = new QComboBox(map);
    for (const auto &p : maps::builtinProviders())
        m_map->addItem(p.name, p.key); // OSM first: the default
    mf->addRow(tr("&Provider:"), m_map);
    m_map_key_label = new QLabel(tr("&API key:"), map);
    m_map_key = new QLineEdit(map);
    m_map_key->setEchoMode(QLineEdit::Password);
    m_map_key_label->setBuddy(m_map_key);
    mf->addRow(m_map_key_label, m_map_key);
    mf->addRow(text(tr("Providers marked as needing a key work only with your own key. It is kept in the "
                       "desktop keyring."),
                    map));
    connect(m_map, &QComboBox::currentIndexChanged, map, [this, map] {
        updateMap();
        map->changed();
    });
    connect(m_map_key, &QLineEdit::textChanged, map, &CheckedPage::changed);
    updateMap();
    setPage(MapPage, map);

    // --- plane feed -------------------------------------------------------------
    auto *feed = new CheckedPage([this] { return feedComplete(); });
    feed->setTitle(tr("Plane Feed"));
    feed->setSubTitle(tr("Where live plane positions come from. Each feed has its own terms of use."));
    auto *fl = new QVBoxLayout(feed);
    m_feed = new QComboBox(feed);
    m_feed->addItem(tr("No plane feed for now"));
    for (const auto &f : m_feeds)
        m_feed->addItem(f.name);
    fl->addWidget(m_feed);
    m_feed_info = text({}, feed);
    fl->addWidget(m_feed_info);
    m_disclaimer = new QPlainTextEdit(feed);
    m_disclaimer->setReadOnly(true);
    fl->addWidget(m_disclaimer, 1);
    m_accept = new QCheckBox(tr("I have read the terms of this feed and accept them."), feed);
    fl->addWidget(m_accept);
    connect(m_feed, &QComboBox::currentIndexChanged, feed, [this, feed] {
        updateFeed();
        feed->changed();
    });
    connect(m_accept, &QCheckBox::toggled, feed, &CheckedPage::changed);
    if (!m_feeds.empty())
        m_feed->setCurrentIndex(1);
    updateFeed();
    setPage(FeedPage, feed);

    // --- finish -----------------------------------------------------------------
    auto *finish = new CheckedPage;
    finish->setTitle(tr("Ready"));
    auto *fin = new QVBoxLayout(finish);
    m_summary = text({}, finish);
    fin->addWidget(m_summary);
    fin->addStretch(1);
    setPage(FinishPage, finish);
}

void FirstRunWizard::initializePage(int id)
{
    QWizard::initializePage(id);
    if (id == ElevationPage) {
        // centre the area on the station, unless the user already set it for this locator
        const QString loc = m_loc->text().trimmed().toUpper();
        if (loc != m_area_for) {
            if (const auto p = maidenhead::toLatLon(loc.toStdString())) {
                const geo::GeoRect r = defaultArea(*p);
                m_min_lat->setValue(r.min_lat_deg);
                m_max_lat->setValue(r.max_lat_deg);
                m_min_lon->setValue(r.min_lon_deg);
                m_max_lon->setValue(r.max_lon_deg);
                m_area_for = loc;
            }
        }
        updateTiles();
    } else if (id == FinishPage) {
        const FirstRunChoices c = choices();
        QString s = tr("Station: %1 in %2.").arg(c.call, c.locator);
        s += QLatin1Char('\n');
        s += c.download_elevation ? tr("Elevation data (%1) will be downloaded in the background.")
                                        .arg(QString::fromLatin1(elevation::model::name(c.model)))
                                  : tr("Elevation data (%1) will not be downloaded now.")
                                        .arg(QString::fromLatin1(elevation::model::name(c.model)));
        s += QLatin1Char('\n');
        s += tr("Map: %1.").arg(m_map->currentText());
        s += QLatin1Char('\n');
        s += c.feed ? tr("Plane feed: %1.").arg(c.feed->name) : tr("No plane feed.");
        s += QStringLiteral("\n\n");
        s += tr("You can change all of this later in the options.");
        m_summary->setText(s);
    }
}

QRadioButton *FirstRunWizard::modelButton(elevation::Model model) const
{
    switch (model) {
    case elevation::Model::Globe: return m_globe;
    case elevation::Model::Glo90: return m_glo90;
    case elevation::Model::Glo30: return m_glo30;
    }
    return nullptr;
}

bool FirstRunWizard::stationComplete() const
{
    const std::string loc = upper(m_loc);
    return callsign::isValid(upper(m_call)) && loc.size() >= 6 && maidenhead::isValid(loc);
}

geo::GeoRect FirstRunWizard::currentArea() const
{
    return geo::GeoRect{.min_lat_deg = m_min_lat->value(),
                        .min_lon_deg = m_min_lon->value(),
                        .max_lat_deg = m_max_lat->value(),
                        .max_lon_deg = m_max_lon->value()};
}

bool FirstRunWizard::areaComplete() const
{
    const geo::GeoRect r = currentArea();
    return r.min_lat_deg < r.max_lat_deg && r.min_lon_deg != r.max_lon_deg;
}

void FirstRunWizard::updateTiles()
{
    if (!areaComplete()) {
        m_tiles->setText(tr("South must be below north, and west must differ from east."));
        return;
    }
    const auto count = elevation::tilesInBox(currentArea()).size();
    m_tiles->setText(
        tr("%n tile(s) of 1° × 1°; tiles over open sea are skipped.", nullptr, static_cast<int>(count)));
}

void FirstRunWizard::updateMap()
{
    const auto p = maps::providerByKey(m_map->currentData().toString());
    const bool key = p && p->needs_api_key;
    m_map_key_label->setVisible(key);
    m_map_key->setVisible(key);
}

bool FirstRunWizard::mapComplete() const
{
    const auto p = maps::providerByKey(m_map->currentData().toString());
    return p && (!p->needs_api_key || !m_map_key->text().trimmed().isEmpty());
}

const FeedDescriptor *FirstRunWizard::currentFeed() const
{
    const int i = m_feed->currentIndex() - 1; // entry 0 is "no feed"
    if (i < 0 || std::cmp_greater_equal(i, m_feeds.size()))
        return nullptr;
    return &m_feeds[static_cast<std::size_t>(i)];
}

void FirstRunWizard::updateFeed()
{
    const FeedDescriptor *f = currentFeed();
    const bool terms = f && !f->disclaimer.trimmed().isEmpty();
    m_feed_info->setText(f ? f->info : QString());
    m_disclaimer->setPlainText(terms ? f->disclaimer : QString());
    m_disclaimer->setVisible(terms);
    m_accept->setVisible(terms);
    // terms accepted before stay accepted; anything else must be ticked again
    m_accept->setChecked(terms && !needsAcceptance(*f, m_accepted_terms));
}

bool FirstRunWizard::feedComplete() const
{
    const FeedDescriptor *f = currentFeed();
    return !f || f->disclaimer.trimmed().isEmpty() || m_accept->isChecked();
}

FirstRunChoices FirstRunWizard::choices() const
{
    FirstRunChoices c;
    c.call = m_call->text().trimmed().toUpper();
    c.locator = m_loc->text().trimmed().toUpper();
    c.model = m_globe->isChecked()   ? elevation::Model::Globe
              : m_glo30->isChecked() ? elevation::Model::Glo30
                                     : elevation::Model::Glo90;
    c.area = currentArea();
    c.download_elevation = m_download->isChecked();
    c.map_provider = m_map->currentData().toString();
    if (const FeedDescriptor *f = currentFeed()) {
        c.feed = *f;
        if (!f->disclaimer.trimmed().isEmpty() && m_accept->isChecked())
            c.feed_accepted = DisclaimerAcceptance{.feed_name = f->name, .feed_version = f->version};
    }
    return c;
}

Settings FirstRunWizard::settings() const
{
    Settings s = m_settings;
    s.elevation_model = QString::fromLatin1(elevation::model::name(choices().model));
    return s;
}

SecretChanges FirstRunWizard::secretChanges() const
{
    SecretChanges out;
    const auto p = maps::providerByKey(m_map->currentData().toString());
    const QString key = m_map_key->text().trimmed();
    if (p && p->needs_api_key && !key.isEmpty())
        out.thunderforest_api_key = key;
    return out;
}

} // namespace jetsked::gui
