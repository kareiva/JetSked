// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// About JetSked: version, licence, the credit to AirScout by DL2ALF (GPL §5a),
// and the notices the data sources require: Copernicus DEM (verbatim,
// docs/data-sources.md §2), NOAA GLOBE, OpenStreetMap / OpenTopoMap and the
// ODbL airline data.

#include <QDialog>
#include <QString>

QT_BEGIN_NAMESPACE
class QTabWidget;
QT_END_NAMESPACE

namespace jetsked::gui {

class AboutDialog : public QDialog {
    Q_OBJECT
public:
    explicit AboutDialog(QWidget *parent = nullptr);

    /// The "About" tab (HTML).
    [[nodiscard]] static QString aboutHtml();
    /// The "Data" tab (HTML): elevation, map and reference-data credits.
    [[nodiscard]] static QString dataCreditsHtml();

    [[nodiscard]] QTabWidget *tabs() const noexcept { return m_tabs; }

private:
    QTabWidget *m_tabs = nullptr;
};

} // namespace jetsked::gui
