// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The radio horizon of a station: the lowest elevation angle and the distance
// of the limiting obstacle for every degree of azimuth, as polar or
// Cartesian plots. Rewrite of AirScout/HorizonDlg.cs. The dialog computes
// nothing: the caller runs propagation::createPropagationHorizon on a worker
// (on calculateRequested()), reports progress and hands over the result.

#include "jetsked/propagation/propagation_horizon.h"

#include <QDialog>
#include <QString>

#include <cstdint>
#include <optional>

QT_BEGIN_NAMESPACE
class QChartView;
class QLabel;
class QProgressBar;
class QPushButton;
class QRadioButton;
QT_END_NAMESPACE

namespace jetsked::gui {

/// The horizon as CSV, upstream's columns (Bearing[deg];Eps_Min[deg];
/// Distance[km];Elevation[m]), C locale, ';' separated, eight decimals.
[[nodiscard]] QString horizonCsv(const propagation::PropagationHorizon &horizon);

class HorizonDialog : public QDialog {
    Q_OBJECT
public:
    enum class Plot : std::uint8_t { Polar, Cartesian };

    explicit HorizonDialog(QWidget *parent = nullptr);

    /// One line about the station and parameters, shown above the plots.
    void setDescription(const QString &text);
    /// Suggested file name for the CSV export (without directory).
    void setExportFileName(const QString &name);
    /// While the caller computes: the last finished bearing (0–359).
    void setProgress(int bearing_deg);
    void setHorizon(const propagation::PropagationHorizon &horizon);
    /// The computation failed or was cancelled.
    void setFailed(const QString &message);

    void setPlot(Plot plot);
    [[nodiscard]] Plot plot() const noexcept { return m_plot; }
    [[nodiscard]] const std::optional<propagation::PropagationHorizon> &horizon() const noexcept
    {
        return m_horizon;
    }

    [[nodiscard]] QChartView *elevationView() const noexcept { return m_eps_view; }
    [[nodiscard]] QChartView *distanceView() const noexcept { return m_dist_view; }
    [[nodiscard]] QPushButton *calculateButton() const noexcept { return m_calculate; }
    [[nodiscard]] QPushButton *exportButton() const noexcept { return m_export; }

Q_SIGNALS:
    /// The user pressed Calculate; start the computation.
    void calculateRequested();

private:
    void rebuildCharts();
    void exportCsv();

    std::optional<propagation::PropagationHorizon> m_horizon;
    Plot m_plot = Plot::Polar;
    QString m_export_name;
    QLabel *m_description = nullptr;
    QLabel *m_status = nullptr;
    QProgressBar *m_progress = nullptr;
    QRadioButton *m_polar = nullptr;
    QRadioButton *m_cartesian = nullptr;
    QChartView *m_eps_view = nullptr;
    QChartView *m_dist_view = nullptr;
    QPushButton *m_calculate = nullptr;
    QPushButton *m_export = nullptr;
};

} // namespace jetsked::gui
