// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/first_run_wizard.h"

#include <catch2/catch_test_macros.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QRadioButton>

using namespace jetsked;
using namespace jetsked::gui;

namespace {

std::vector<FeedDescriptor> feeds()
{
    return {FeedDescriptor{.name = QStringLiteral("Local receiver"),
                           .version = QStringLiteral("1.0"),
                           .info = {},
                           .disclaimer = {}},
            FeedDescriptor{.name = QStringLiteral("Remote feed"),
                           .version = QStringLiteral("2.0"),
                           .info = {},
                           .disclaimer = QStringLiteral("Terms.")}};
}

} // namespace

TEST_CASE("first-run wizard collects the choices", "[gui][wizard]")
{
    FirstRunWizard w(Settings{}, feeds());
    const QWizardPage *station = w.page(FirstRunWizard::StationPage);
    CHECK_FALSE(station->isComplete());
    w.callEdit()->setText(QStringLiteral("xx0aaa"));
    w.locatorEdit()->setText(QStringLiteral("KO24"));
    CHECK_FALSE(station->isComplete()); // 6 characters at least
    w.locatorEdit()->setText(QStringLiteral("ko24pr"));
    CHECK(station->isComplete());

    // the area is centred on the station when the page opens
    w.setStartId(FirstRunWizard::ElevationPage);
    w.restart();
    CHECK(w.minLatBox()->value() < 54.7);
    CHECK(w.maxLatBox()->value() > 54.7);
    CHECK(w.page(FirstRunWizard::ElevationPage)->isComplete());
    CHECK_FALSE(w.tileCountLabel()->text().isEmpty());
    w.modelButton(elevation::Model::Globe)->setChecked(true);

    // OSM is the default; Thunderforest needs a key
    CHECK(w.mapCombo()->currentData().toString() == QStringLiteral("osm"));
    const QWizardPage *map = w.page(FirstRunWizard::MapPage);
    CHECK(map->isComplete());
    w.mapCombo()->setCurrentIndex(w.mapCombo()->findData(QStringLiteral("thunderforest-outdoors")));
    CHECK_FALSE(map->isComplete());
    w.mapKeyEdit()->setText(QStringLiteral("key"));
    CHECK(map->isComplete());

    // a feed with terms cannot be chosen before they are accepted
    const QWizardPage *feed = w.page(FirstRunWizard::FeedPage);
    w.feedCombo()->setCurrentIndex(1); // no terms
    CHECK(feed->isComplete());
    w.feedCombo()->setCurrentIndex(2);
    CHECK_FALSE(feed->isComplete());
    w.acceptTermsBox()->setChecked(true);
    CHECK(feed->isComplete());

    const FirstRunChoices c = w.choices();
    CHECK(c.call == QStringLiteral("XX0AAA"));
    CHECK(c.locator == QStringLiteral("KO24PR"));
    CHECK(c.model == elevation::Model::Globe);
    CHECK(c.map_provider == QStringLiteral("thunderforest-outdoors"));
    REQUIRE(c.feed);
    CHECK(c.feed->name == QStringLiteral("Remote feed"));
    REQUIRE(c.feed_accepted);
    CHECK(c.feed_accepted->key() == QStringLiteral("Remote feed/2.0"));
    CHECK(w.settings().elevation_model == QStringLiteral("globe"));
    CHECK(w.secretChanges().thunderforest_api_key == QStringLiteral("key"));
}

TEST_CASE("first-run wizard remembers accepted terms", "[gui][wizard]")
{
    const FirstRunWizard w(Settings{}, feeds(), {QStringLiteral("Remote feed/2.0")});
    w.feedCombo()->setCurrentIndex(2);
    CHECK(w.acceptTermsBox()->isChecked());
    CHECK(w.page(FirstRunWizard::FeedPage)->isComplete());
    w.feedCombo()->setCurrentIndex(0); // no feed
    CHECK(w.page(FirstRunWizard::FeedPage)->isComplete());
    CHECK_FALSE(w.choices().feed);
}

TEST_CASE("default download area", "[gui][wizard]")
{
    const auto r = FirstRunWizard::defaultArea({.lat_deg = 54.7, .lon_deg = 25.3});
    CHECK(r.min_lat_deg == 45.0);
    CHECK(r.max_lat_deg == 64.0);
    CHECK(r.min_lon_deg < 10.0);
    CHECK(r.max_lon_deg > 40.0);
    const auto pole = FirstRunWizard::defaultArea({.lat_deg = 85.0, .lon_deg = 179.0});
    CHECK(pole.max_lat_deg == 90.0);
    CHECK(pole.min_lon_deg > pole.max_lon_deg); // crosses the antimeridian
}
