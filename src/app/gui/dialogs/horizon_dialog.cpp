// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/horizon_dialog.h"

#include <QChart>
#include <QChartView>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineSeries>
#include <QMessageBox>
#include <QPolarChart>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QVBoxLayout>
#include <QValueAxis>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace jetsked::gui {

namespace {

bool known(const propagation::HorizonPoint &p)
{
    return std::isfinite(p.eps_min_rad) && p.eps_min_rad > std::numeric_limits<double>::lowest();
}

/// One value per bearing, nullopt where the horizon has none.
using Values = std::array<std::optional<double>, propagation::PropagationHorizon::kBearings>;

QChart *makeChart(const Values &values, bool polar, const QString &value_title)
{
    QChart *chart = polar ? new QPolarChart : new QChart; // owned by the view it is set on
    chart->legend()->hide();
    chart->setMargins(QMargins(2, 2, 2, 2));

    auto *series = new QLineSeries;
    series->setPen(QPen(Qt::darkBlue, 2.0));
    double low = std::numeric_limits<double>::max();
    double high = std::numeric_limits<double>::lowest();
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::optional<double> v = values[i];
        if (!v)
            continue;
        series->append(static_cast<double>(i), *v);
        low = std::min(low, *v);
        high = std::max(high, *v);
    }
    if (const std::optional<double> first = values[0]; polar && first)
        series->append(360.0, *first); // close the ring
    if (low > high) {
        low = 0.0;
        high = 1.0;
    }
    const double pad = std::max((high - low) * 0.1, 0.1);

    auto *bearing = new QValueAxis;
    bearing->setRange(0.0, 360.0);
    bearing->setTickCount(polar ? 9 : 13);
    bearing->setLabelFormat(QStringLiteral("%.0f"));
    auto *value = new QValueAxis;
    value->setRange(polar ? low - pad : std::min(low - pad, 0.0), high + pad);
    value->setLabelFormat(QStringLiteral("%.1f"));
    chart->addSeries(series);
    if (polar) {
        auto *p = static_cast<QPolarChart *>(chart);
        p->addAxis(bearing, QPolarChart::PolarOrientationAngular);
        p->addAxis(value, QPolarChart::PolarOrientationRadial);
    } else {
        bearing->setTitleText(HorizonDialog::tr("Bearing [°]"));
        value->setTitleText(value_title);
        chart->addAxis(bearing, Qt::AlignBottom);
        chart->addAxis(value, Qt::AlignLeft);
    }
    series->attachAxis(bearing);
    series->attachAxis(value);
    return chart;
}

void replaceChart(QChartView *view, QChart *chart)
{
    const QChart *old = view->chart();
    view->setChart(chart); // the view does not delete the chart it replaces
    delete old;
}

} // namespace

// port of AirScout/HorizonDlg.cs:btn_Horizon_Export_Click (C locale, ';')
QString horizonCsv(const propagation::PropagationHorizon &horizon)
{
    QString csv = QStringLiteral("Bearing[deg];Eps_Min[deg];Distance[km];Elevation[m]\n");
    for (int i = 0; i < propagation::PropagationHorizon::kBearings; ++i) {
        const auto &p = horizon.points()[static_cast<std::size_t>(i)];
        csv += QStringLiteral("%1;%2;%3;%4\n")
                   .arg(i)
                   .arg(p.eps_min_rad / std::numbers::pi * 180.0, 0, 'f', 8)
                   .arg(p.dist_km, 0, 'f', 8)
                   .arg(p.elv_m, 0, 'f', 8);
    }
    return csv;
}

HorizonDialog::HorizonDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Radio Horizon"));
    auto *layout = new QVBoxLayout(this);

    m_description = new QLabel(this);
    m_description->setTextFormat(Qt::PlainText);
    m_description->setWordWrap(true);
    layout->addWidget(m_description);

    auto *options = new QHBoxLayout;
    m_polar = new QRadioButton(tr("&Polar"), this);
    m_cartesian = new QRadioButton(tr("&Cartesian"), this);
    m_polar->setChecked(true);
    options->addWidget(new QLabel(tr("Plot:"), this));
    options->addWidget(m_polar);
    options->addWidget(m_cartesian);
    options->addStretch(1);
    layout->addLayout(options);

    auto *charts = new QHBoxLayout;
    auto *eps_box = new QVBoxLayout;
    eps_box->addWidget(new QLabel(tr("Minimum elevation angle versus true north [°]"), this));
    m_eps_view = new QChartView(this);
    m_eps_view->setRenderHint(QPainter::Antialiasing);
    m_eps_view->setMinimumSize(300, 300);
    eps_box->addWidget(m_eps_view, 1);
    auto *dist_box = new QVBoxLayout;
    dist_box->addWidget(new QLabel(tr("Horizon distance versus true north [km]"), this));
    m_dist_view = new QChartView(this);
    m_dist_view->setRenderHint(QPainter::Antialiasing);
    m_dist_view->setMinimumSize(300, 300);
    dist_box->addWidget(m_dist_view, 1);
    charts->addLayout(eps_box, 1);
    charts->addLayout(dist_box, 1);
    layout->addLayout(charts, 1);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, propagation::PropagationHorizon::kBearings);
    m_progress->setVisible(false);
    layout->addWidget(m_progress);
    m_status = new QLabel(tr("Press Calculate to begin the calculation."), this);
    m_status->setTextFormat(Qt::PlainText);
    layout->addWidget(m_status);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_calculate = buttons->addButton(tr("C&alculate"), QDialogButtonBox::ActionRole);
    m_export = buttons->addButton(tr("&Export to CSV…"), QDialogButtonBox::ActionRole);
    m_export->setEnabled(false);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_calculate, &QPushButton::clicked, this, [this] {
        m_calculate->setEnabled(false);
        m_export->setEnabled(false);
        m_progress->setValue(0);
        m_progress->setVisible(true);
        m_status->setText(tr("Calculating…"));
        Q_EMIT calculateRequested();
    });
    connect(m_export, &QPushButton::clicked, this, &HorizonDialog::exportCsv);
    connect(m_polar, &QRadioButton::toggled, this,
            [this](bool on) { setPlot(on ? Plot::Polar : Plot::Cartesian); });

    rebuildCharts();
    resize(760, 520);
}

void HorizonDialog::setDescription(const QString &text)
{
    m_description->setText(text);
}

void HorizonDialog::setExportFileName(const QString &name)
{
    m_export_name = name;
}

void HorizonDialog::setProgress(int bearing_deg)
{
    m_progress->setVisible(true);
    m_progress->setValue(std::clamp(bearing_deg + 1, 0, propagation::PropagationHorizon::kBearings));
}

void HorizonDialog::setHorizon(const propagation::PropagationHorizon &horizon)
{
    m_horizon = horizon;
    m_progress->setVisible(false);
    m_calculate->setEnabled(true);
    m_export->setEnabled(true);
    m_status->setText(horizon.isValid()
                          ? tr("Done.")
                          : tr("Done, but elevation data is missing for parts of the horizon; download it "
                               "for a complete result."));
    rebuildCharts();
}

void HorizonDialog::setFailed(const QString &message)
{
    m_progress->setVisible(false);
    m_calculate->setEnabled(true);
    m_export->setEnabled(m_horizon.has_value());
    m_status->setText(message);
}

void HorizonDialog::setPlot(Plot plot)
{
    if (m_plot == plot)
        return;
    m_plot = plot;
    const QSignalBlocker block(m_polar);
    m_polar->setChecked(plot == Plot::Polar);
    m_cartesian->setChecked(plot == Plot::Cartesian);
    rebuildCharts();
}

void HorizonDialog::rebuildCharts()
{
    Values eps{};
    Values dist{};
    if (m_horizon) {
        for (std::size_t i = 0; i < eps.size(); ++i) {
            const auto &p = m_horizon->points()[i];
            if (!known(p))
                continue;
            eps[i] = p.eps_min_rad / std::numbers::pi * 180.0;
            dist[i] = p.dist_km;
        }
    }
    const bool polar = m_plot == Plot::Polar;
    replaceChart(m_eps_view, makeChart(eps, polar, tr("Elevation angle [°]")));
    replaceChart(m_dist_view, makeChart(dist, polar, tr("Distance [km]")));
}

void HorizonDialog::exportCsv()
{
    if (!m_horizon)
        return;
    const QString name = m_export_name.isEmpty() ? QStringLiteral("horizon.csv") : m_export_name;
    const QString file = QFileDialog::getSaveFileName(this, tr("Export Horizon"), QDir::home().filePath(name),
                                                      tr("CSV files (*.csv)"));
    if (file.isEmpty())
        return;
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text) || out.write(horizonCsv(*m_horizon).toUtf8()) < 0 ||
        !out.commit())
        QMessageBox::warning(this, tr("Export Horizon"),
                             tr("Cannot write %1: %2").arg(file, out.errorString()));
}

} // namespace jetsked::gui
