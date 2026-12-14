// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/about_dialog.h"
#include "jetsked/gui/disclaimer_dialog.h"
#include "jetsked/gui/horizon_dialog.h"
#include "jetsked/gui/options_dialog.h"
#include "jetsked/gui/secret_store.h"
#include "jetsked/gui/station_dialog.h"

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QChartView>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

using namespace jetsked;
using namespace jetsked::gui;

namespace {

FeedDescriptor testFeed()
{
    return {.name = QStringLiteral("Test Feed"),
            .version = QStringLiteral("1.2"),
            .info = QStringLiteral("A feed for tests."),
            .disclaimer = QStringLiteral("Use at your own risk.")};
}

/// Simulate typing: textEdited is what marks a secret as changed.
void type(QLineEdit *edit, const QString &text)
{
    edit->selectAll();
    edit->insert(text);
}

/// A keyring that does not answer until told to, like QtKeychain did when a
/// read callback opened the options dialog: its job queue then stalled.
class SilentSecretStore final : public SecretStore {
public:
    void read(const QString &key, QObject *context, ReadCallback done) override
    {
        m_pending.push_back({key, context, std::move(done)});
    }
    void write(const QString & /*key*/, const QString & /*value*/, QObject * /*context*/,
               WriteCallback /*done*/) override
    {}
    /// Answer the pending read of \p key.
    void answer(const QString &key, const std::optional<QString> &value)
    {
        for (const Pending &p : m_pending)
            if (p.key == key && p.context)
                p.done(value, {});
    }

private:
    struct Pending {
        QString key;
        QPointer<QObject> context;
        ReadCallback done;
    };
    std::vector<Pending> m_pending;
};

} // namespace

TEST_CASE("feed disclaimer needs explicit acceptance", "[gui][dialogs]")
{
    const FeedDescriptor kFeed = testFeed();
    CHECK(needsAcceptance(kFeed, {}));
    CHECK_FALSE(needsAcceptance(kFeed, {QStringLiteral("Test Feed/1.2")}));
    CHECK(needsAcceptance(kFeed, {QStringLiteral("Test Feed/1.1")})); // a new version asks again
    FeedDescriptor own = kFeed;
    own.disclaimer = QStringLiteral("  ");
    CHECK_FALSE(needsAcceptance(own, {}));

    SECTION("accept only after ticking the box")
    {
        const DisclaimerDialog d(kFeed);
        CHECK_FALSE(d.acceptButton()->isEnabled());
        d.acceptButton()->click(); // disabled: nothing happens
        CHECK_FALSE(d.acceptance());
        d.confirmBox()->setChecked(true);
        CHECK(d.acceptButton()->isEnabled());
        d.acceptButton()->click();
        REQUIRE(d.acceptance());
        CHECK(d.acceptance()->key() == QStringLiteral("Test Feed/1.2"));
    }
    SECTION("declining gives no acceptance")
    {
        const DisclaimerDialog d(kFeed);
        d.confirmBox()->setChecked(true);
        d.declineButton()->click();
        CHECK_FALSE(d.acceptance());
    }
}

TEST_CASE("options notes get the height their text needs", "[gui][dialogs]")
{
    // A page taller than the dialog used to squeeze its word-wrapped notes
    // into lines drawn over each other; the pages now scroll instead.
    Settings s;
    s.feeds_enabled = QStringList{QStringLiteral("opensky")};
    MemorySecretStore secrets;
    OptionsDialog d(s, secrets);
    d.resize(560, 420);
    d.show();
    for (int i = 0; i < d.tabs()->count(); ++i) {
        d.tabs()->setCurrentIndex(i);
        QApplication::processEvents();
        for (const QLabel *l : d.tabs()->currentWidget()->findChildren<QLabel *>()) {
            if (!l->wordWrap() || !l->isVisibleTo(d.tabs()->currentWidget()) || l->text().isEmpty())
                continue;
            INFO(d.tabs()->tabText(i).toStdString() << ": " << l->text().toStdString());
            CHECK(l->height() >= l->heightForWidth(l->width()));
        }
    }
    if (const QByteArray shot = qgetenv("JETSKED_SHOT"); !shot.isEmpty()) {
        d.showFeedsPage();
        QApplication::processEvents();
        d.grab().save(QString::fromLocal8Bit(shot));
    }
}

TEST_CASE("options dialog edits the ON4KST login", "[gui][dialogs]")
{
    Settings s;
    s.my_call = QStringLiteral("XX0AAA");
    MemorySecretStore secrets;
    secrets.write(QString(secret_keys::kKstPassword), QStringLiteral("old"), nullptr, {});
    OptionsDialog d(s, secrets);
    CHECK(d.kstCallEdit()->text().isEmpty());
    CHECK(d.kstCallEdit()->placeholderText() == u"XX0AAA"); // empty: my call
    CHECK(d.kstPasswordEdit()->text() == u"old");
    CHECK(d.kstRoomCombo()->currentData().toInt() == 2);
    CHECK(d.settings() == s);
    CHECK(d.secretChanges().empty());

    d.kstCallEdit()->setText(QStringLiteral("xx0aaa/p"));
    d.kstRoomCombo()->setCurrentIndex(d.kstRoomCombo()->findData(3));
    d.kstPasswordEdit()->setText(QStringLiteral("new"));
    Q_EMIT d.kstPasswordEdit()->textEdited(QStringLiteral("new"));
    CHECK(d.isInputValid());
    CHECK(d.settings().kst_call == u"XX0AAA/P");
    CHECK(d.settings().kst_category == 3);
    CHECK(d.secretChanges().kst_password == QStringLiteral("new"));

    d.kstCallEdit()->setText(QStringLiteral("not a call"));
    CHECK_FALSE(d.isInputValid());
    d.showChatPage();
    CHECK(d.tabs()->tabText(d.tabs()->currentIndex()) == u"&Chat");
}

TEST_CASE("options dialog unlocks secret fields when the keyring does not answer", "[gui][dialogs]")
{
    SilentSecretStore secrets;
    const OptionsDialog d(Settings{}, secrets);
    const std::array edits{d.thunderforestKeyEdit(), d.openSkySecretEdit(), d.kstPasswordEdit()};
    for (const QLineEdit *e : edits)
        CHECK_FALSE(e->isEnabled());
    REQUIRE(d.keyringTimer()->isActive());
    CHECK(d.keyringTimer()->interval() >= 1000);

    d.keyringTimer()->start(0);
    while (d.keyringTimer()->isActive())
        QApplication::processEvents();
    for (const QLineEdit *e : edits) {
        CHECK(e->isEnabled());
        CHECK(e->text().isEmpty());
    }
    CHECK_FALSE(d.keyringStatusLabel()->isHidden());
    CHECK(d.secretChanges().empty());

    type(d.kstPasswordEdit(), QStringLiteral("typed"));
    CHECK(d.secretChanges().kst_password == QStringLiteral("typed"));

    // a late answer fills untouched fields and leaves typed ones alone
    secrets.answer(QString(secret_keys::kOpenSkyClientSecret), QStringLiteral("late"));
    secrets.answer(QString(secret_keys::kKstPassword), QStringLiteral("stored"));
    CHECK(d.openSkySecretEdit()->text() == u"late");
    CHECK(d.kstPasswordEdit()->text() == u"typed");
    CHECK(d.secretChanges().kst_password == QStringLiteral("typed"));
    CHECK_FALSE(d.secretChanges().opensky_client_secret);
}

TEST_CASE("options dialog needs no keyring timeout when the keyring answers", "[gui][dialogs]")
{
    MemorySecretStore secrets;
    const OptionsDialog d(Settings{}, secrets);
    CHECK_FALSE(d.keyringTimer()->isActive());
    CHECK(d.kstPasswordEdit()->isEnabled());
    CHECK(d.keyringStatusLabel()->isHidden());
}

TEST_CASE("options dialog edits a copy of the settings", "[gui][dialogs]")
{
    Settings s;
    s.elevation_model = QStringLiteral("glo30");
    s.server_name = QStringLiteral("XX");
    s.web_port = 8080;
    MemorySecretStore secrets;
    secrets.write(QString(secret_keys::kThunderforestApiKey), QStringLiteral("old-key"), nullptr, {});

    OptionsDialog d(s, secrets);
    INFO(d.inputError().value_or(QString()).toStdString());
    CHECK(d.isInputValid());
    CHECK(d.settings() == s); // unchanged round trip
    CHECK(d.thunderforestKeyEdit()->text() == QStringLiteral("old-key"));
    CHECK(d.secretChanges().empty());

    d.modelCombo()->setCurrentIndex(d.modelCombo()->findData(QStringLiteral("globe")));
    d.mirrorEdit()->setText(QStringLiteral("https://tiles.example.org/v1"));
    d.bestCaseBox()->setChecked(false);
    d.udpPortBox()->setValue(12060);
    d.webAddressEdit()->setText(QStringLiteral("0.0.0.0"));
    const Settings edited = d.settings();
    CHECK(edited.elevation_model == QStringLiteral("globe"));
    CHECK(edited.elevation_mirror_url == QStringLiteral("https://tiles.example.org/v1/"));
    CHECK_FALSE(edited.best_case_elevation);
    CHECK(edited.server_udp_port == 12060);
    CHECK(edited.web_address == QStringLiteral("0.0.0.0"));
    CHECK(edited.web_port == 8080);

    SECTION("invalid input blocks OK")
    {
        d.mirrorEdit()->setText(QStringLiteral("http://tiles.example.org/"));
        CHECK_FALSE(d.isInputValid());
        d.mirrorEdit()->setText(QStringLiteral("https://tiles.example.org/"));
        d.serverNameEdit()->setText(QStringLiteral("A B"));
        CHECK_FALSE(d.isInputValid());
        d.serverNameEdit()->setText(QStringLiteral("AS"));
        d.webAddressEdit()->setText(QStringLiteral("example.org"));
        CHECK_FALSE(d.isInputValid());
        d.webAddressEdit()->setText(QStringLiteral("localhost"));
        CHECK(d.isInputValid());
    }
    SECTION("secrets the user changes are reported, then stored by the caller")
    {
        type(d.thunderforestKeyEdit(), QStringLiteral("new-key"));
        type(d.openSkySecretEdit(), QStringLiteral("s3cret"));
        const SecretChanges c = d.secretChanges();
        CHECK(c.thunderforest_api_key == QStringLiteral("new-key"));
        CHECK(c.opensky_client_secret == QStringLiteral("s3cret"));
        applySecretChanges(secrets, c);
        CHECK(secrets.entries().value(QString(secret_keys::kThunderforestApiKey)) ==
              QStringLiteral("new-key"));
        CHECK(secrets.entries().value(QString(secret_keys::kOpenSkyClientSecret)) ==
              QStringLiteral("s3cret"));
    }
    SECTION("plane feeds: the switches and their settings")
    {
        CHECK(d.isInputValid());
        // UX.md rule 1: missing values switch the feed off, OK stays enabled
        d.receiverBox()->setChecked(true);
        CHECK(d.isInputValid());
        CHECK_FALSE(d.settings().feeds_enabled.contains(QStringLiteral("receiver")));
        // rule 2: a malformed value blocks OK
        d.receiverUrlEdit()->setText(QStringLiteral("ftp://192.168.1.10/"));
        CHECK_FALSE(d.isInputValid());
        d.receiverUrlEdit()->setText(QStringLiteral("http://192.168.1.10/dump1090"));
        CHECK(d.isInputValid());
        d.openSkyBox()->setChecked(true);
        CHECK(d.isInputValid());
        CHECK_FALSE(d.settings().feeds_enabled.contains(QStringLiteral("opensky")));
        d.openSkyIdEdit()->setText(QStringLiteral("xx-client"));
        CHECK(d.isInputValid());
        d.adsbLolBox()->setChecked(true);
        const Settings f = d.settings();
        CHECK(f.feeds_enabled ==
              QStringList{QStringLiteral("receiver"), QStringLiteral("adsblol"), QStringLiteral("opensky")});
        CHECK(f.feed_url == QStringLiteral("http://192.168.1.10/dump1090"));
        CHECK(f.opensky_client_id == QStringLiteral("xx-client"));
        d.receiverBox()->setChecked(false);
        CHECK(d.settings().feeds_enabled ==
              QStringList{QStringLiteral("adsblol"), QStringLiteral("opensky")});
        CHECK(d.settings().feed_url == QStringLiteral("http://192.168.1.10/dump1090")); // kept while off
        d.showFeedsPage();
        CHECK(d.tabs()->currentIndex() == 3);
    }
    SECTION("OpenSky radius, interval and the credit estimate")
    {
        CHECK(d.openSkyRadiusBox()->value() == 250);
        CHECK(d.openSkyIntervalBox()->value() == 120);
        // within the daily credits: the numbers are only in the tooltips, no
        // text in the dialog (UX.md rule 22)
        CHECK(d.openSkyIntervalBox()->toolTip().contains(u"720 requests"));
        CHECK(d.openSkyRadiusBox()->toolTip().contains(u"720 requests"));
        CHECK(d.openSkyEstimateLabel()->isHidden());
        // a big box asked for often: a warning, OK stays enabled (UX.md)
        d.openSkyRadiusBox()->setValue(1000);
        d.openSkyIntervalBox()->setValue(90);
        CHECK(!d.openSkyEstimateLabel()->isHidden());
        CHECK(d.openSkyEstimateLabel()->text().contains(u"960 requests"));
        CHECK(d.openSkyEstimateLabel()->palette().color(QPalette::WindowText) == QColor(Qt::darkRed));
        CHECK(d.isInputValid());
        d.openSkyIntervalBox()->setValue(600);
        CHECK(d.openSkyEstimateLabel()->isHidden());
        d.openSkyRadiusBox()->setValue(20); // clamped by the spin box
        const Settings f = d.settings();
        CHECK(f.opensky_radius_km == 50);
        CHECK(f.opensky_interval_s == 600);
    }
    SECTION("clearing a secret deletes it")
    {
        type(d.thunderforestKeyEdit(), QString());
        const SecretChanges c = d.secretChanges();
        REQUIRE(c.thunderforest_api_key);
        CHECK(c.thunderforest_api_key->isEmpty());
        applySecretChanges(secrets, c);
        CHECK_FALSE(secrets.entries().contains(QString(secret_keys::kThunderforestApiKey)));
    }
}

TEST_CASE("station dialog", "[gui][dialogs]")
{
    const auto now = std::chrono::sys_seconds{std::chrono::seconds{1'800'000'000}};
    SECTION("a new station by locator")
    {
        const StationDialog d({});
        CHECK_FALSE(d.isInputValid());
        d.callEdit()->setText(QStringLiteral("xx0aaa"));
        CHECK_FALSE(d.isInputValid());
        d.locatorEdit()->setText(QStringLiteral("ko24pr"));
        REQUIRE(d.isInputValid());
        const auto s = d.station(now);
        REQUIRE(s);
        CHECK(s->location.call == "XX0AAA");
        CHECK(s->location.loc == "KO24PR");
        CHECK(s->location.source == stations::GeoSource::FromLoc);
        CHECK(s->qrvs.empty()); // nothing differs from the defaults

        d.qrvBox(Band::B144M, 0)->setValue(25.0);
        d.qrvBox(Band::B144M, 2)->setValue(750.0);
        const auto s2 = d.station(now);
        REQUIRE(s2);
        REQUIRE(s2->qrvs.size() == 1);
        CHECK(s2->qrvs[0].band == Band::B144M);
        CHECK(s2->qrvs[0].antenna_height_m == 25.0);
        CHECK(s2->qrvs[0].power_w == 750.0);
        CHECK(s2->qrvs[0].loc == "KO24PR");
        CHECK(s2->qrvs[0].last_updated == now);
    }
    SECTION("an existing station by position")
    {
        StationData initial;
        initial.location =
            *stations::locationFromPosition("XX9ZZZ", {.lat_deg = 54.5, .lon_deg = 25.25}, now);
        initial.qrvs.push_back(stations::defaultQrv("XX9ZZZ", initial.location.loc, Band::B432M));
        const StationDialog d(initial);
        CHECK(d.byPositionButton()->isChecked());
        CHECK(d.latitudeBox()->value() == 54.5);
        d.latitudeBox()->setValue(54.75);
        const auto s = d.station(now);
        REQUIRE(s);
        CHECK(s->location.source == stations::GeoSource::FromUser);
        CHECK(s->location.position.lat_deg == 54.75);
        CHECK(s->location.loc.size() == 6);
        // the band given initially is kept even though it has default values
        REQUIRE(s->qrvs.size() == 1);
        CHECK(s->qrvs[0].band == Band::B432M);
    }
}

TEST_CASE("horizon dialog exports upstream's CSV columns", "[gui][dialogs]")
{
    std::array<propagation::HorizonPoint, propagation::PropagationHorizon::kBearings> points{};
    points.fill({.dist_km = 10.5, .eps_min_rad = 0.01, .elv_m = 250.0});
    const propagation::PropagationHorizon h({}, points, true);
    const QString csv = horizonCsv(h);
    const QStringList lines = csv.split(u'\n', Qt::SkipEmptyParts);
    REQUIRE(lines.size() == 361);
    CHECK(lines[0] == QStringLiteral("Bearing[deg];Eps_Min[deg];Distance[km];Elevation[m]"));
    CHECK(lines[1] == QStringLiteral("0;0.57295780;10.50000000;250.00000000"));
    CHECK(lines[360].startsWith(QStringLiteral("359;")));

    HorizonDialog d;
    CHECK_FALSE(d.exportButton()->isEnabled());
    bool requested = false;
    QObject::connect(&d, &HorizonDialog::calculateRequested, [&] { requested = true; });
    d.calculateButton()->click();
    CHECK(requested);
    CHECK_FALSE(d.calculateButton()->isEnabled());
    d.setHorizon(h);
    CHECK(d.exportButton()->isEnabled());
    d.setPlot(HorizonDialog::Plot::Cartesian);
    CHECK(d.plot() == HorizonDialog::Plot::Cartesian);
    CHECK(d.elevationView()->chart() != nullptr);
}

TEST_CASE("about dialog carries the required credits", "[gui][dialogs]")
{
    const QString data = AboutDialog::dataCreditsHtml();
    // Copernicus notices verbatim (docs/data-sources.md §2), as HTML-escaped text
    CHECK(data.contains(
        QStringLiteral("produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus "
                       "Defence and Space GmbH 2014-2018 provided under COPERNICUS by the "
                       "European Union and ESA; all rights reserved")));
    CHECK(data.contains(QStringLiteral("liability for any use of the Copernicus WorldDEM-90")));
    CHECK(data.contains(QStringLiteral("https://www.openstreetmap.org/copyright")));
    CHECK(data.contains(QStringLiteral("OpenStreetMap contributors")));
    CHECK(data.contains(QStringLiteral("ODbL")));
    CHECK(AboutDialog::aboutHtml().contains(QStringLiteral("DL2ALF")));
    const AboutDialog d;
    CHECK(d.tabs()->count() == 2);
}
