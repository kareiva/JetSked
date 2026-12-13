// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/about_dialog.h"

#include "jetsked/version.h"

#include <QDialogButtonBox>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace jetsked::gui {

namespace {

// The Copernicus DEM licence (Article 6) requires these notices verbatim, so
// they are not translated. Keep them identical to
// share/jetsked/elevation/NOTICE.txt and docs/data-sources.md §2.
constexpr const char *kCopernicusGlo90 =
    "produced using Copernicus WorldDEM-90 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH "
    "2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved";
constexpr const char *kCopernicusGlo90Liability =
    "The organisations in charge of the Copernicus programme by law or by delegation do not incur any "
    "liability for any use of the Copernicus WorldDEM-90";
constexpr const char *kCopernicusGlo30 =
    "produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH "
    "2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved";
constexpr const char *kCopernicusGlo30Liability =
    "The organisations in charge of the Copernicus programme by law or by delegation do not incur any "
    "liability for any use of the Copernicus WorldDEM-30";

QString notice(const char *text)
{
    return QStringLiteral("<blockquote>%1</blockquote>").arg(QString::fromUtf8(text).toHtmlEscaped());
}

QTextBrowser *browser(const QString &html, QWidget *parent)
{
    auto *b = new QTextBrowser(parent);
    b->setOpenExternalLinks(true);
    b->setHtml(html);
    return b;
}

} // namespace

AboutDialog::AboutDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("About JetSked"));
    auto *layout = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    m_tabs->addTab(browser(aboutHtml(), m_tabs), tr("&About"));
    m_tabs->addTab(browser(dataCreditsHtml(), m_tabs), tr("&Data"));
    layout->addWidget(m_tabs, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    resize(620, 520);
}

QString AboutDialog::aboutHtml()
{
    return tr("<h3>JetSked %1</h3>"
              "<p>Aircraft-scatter propagation prediction for amateur radio.</p>"
              "<p>Copyright © 2026 The JetSked contributors.<br>"
              "JetSked is free software, licensed under the GNU General Public License, "
              "version 3 only. It comes with ABSOLUTELY NO WARRANTY.</p>"
              "<p>JetSked is a modified, rewritten version of "
              "<a href=\"https://github.com/dl2alf/AirScout\">AirScout</a> by DL2ALF.</p>"
              "<p><a href=\"https://github.com/kareiva/JetSked\">github.com/kareiva/JetSked</a></p>")
        .arg(QString::fromLatin1(jetsked::kVersionFull));
}

QString AboutDialog::dataCreditsHtml()
{
    QString html;
    html += tr("<h4>Elevation data</h4>"
               "<p>JetSked's elevation tiles are converted and resampled from the data sets below. "
               "They are not endorsed by the Copernicus programme.</p>");
    html += tr("<p><b>GLOBE</b>: GLOBE Task Team and others (Hastings, D.A., Dunbar, P.K., et al.), 1999. "
               "The Global Land One-kilometer Base Elevation (GLOBE) Digital Elevation Model, Version 1.0. "
               "NOAA National Geophysical Data Center, Boulder, Colorado.</p>");
    html += tr("<p><b>Copernicus GLO-90</b>:</p>");
    html += notice(kCopernicusGlo90);
    html += notice(kCopernicusGlo90Liability);
    html += tr("<p><b>Copernicus GLO-30</b>:</p>");
    html += notice(kCopernicusGlo30);
    html += notice(kCopernicusGlo30Liability);
    html += tr("<p>Recipients are bound by the same Copernicus DEM licence terms.</p>");

    html += tr("<h4>Plane feeds</h4>"
               "<p>adsb.lol data is made available under the "
               "<a href=\"https://opendatacommons.org/licenses/odbl/1-0/\">Open Database License (ODbL) 1.0</a> "
               "by <a href=\"https://adsb.lol\">adsb.lol</a>.</p>"
               "<p>OpenSky data: The OpenSky Network, "
               "<a href=\"https://opensky-network.org\">https://opensky-network.org</a>.</p>");

    html += tr(
        "<h4>Maps</h4>"
        "<p>Map data © <a href=\"https://www.openstreetmap.org/copyright\">OpenStreetMap contributors</a>, "
        "available under the Open Database License (ODbL).</p>"
        "<p>OpenTopoMap: map data © OpenStreetMap contributors, SRTM; map style © "
        "<a href=\"https://opentopomap.org/about\">OpenTopoMap</a> (CC-BY-SA).</p>"
        "<p>Thunderforest: maps © <a href=\"https://www.thunderforest.com/\">www.thunderforest.com</a>, "
        "data © <a href=\"https://www.openstreetmap.org/copyright\">OpenStreetMap contributors</a>.</p>");

    html +=
        tr("<h4>Aircraft and airport data</h4>"
           "<p>Airline data from <a href=\"https://openflights.org/data\">OpenFlights</a>, made available "
           "under the <a href=\"https://opendatacommons.org/licenses/odbl/1-0/\">Open Database License "
           "(ODbL) v1.0</a>; its contents under the Database Contents License (DbCL) v1.0.</p>"
           "<p>Airports from <a href=\"https://ourairports.com/data/\">OurAirports</a> (public domain). "
           "Aircraft registrations and type designators from the US Federal Aviation Administration "
           "(public domain).</p>");
    return html;
}

} // namespace jetsked::gui
