// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/station_dialog.h"

#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpressionValidator>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace jetsked::gui {

namespace {

constexpr int kDecimals = 1;

double rounded(double v)
{
    const double f = std::pow(10.0, kDecimals);
    return std::round(v * f) / f;
}

QDoubleSpinBox *spinBox(double min, double max, const QString &suffix, QWidget *parent)
{
    auto *b = new QDoubleSpinBox(parent);
    b->setRange(min, max);
    b->setDecimals(kDecimals);
    b->setSuffix(suffix);
    b->setFrame(false);
    return b;
}

std::string toStd(const QString &s)
{
    return s.trimmed().toUpper().toStdString();
}

} // namespace

StationDialog::StationDialog(const StationData &initial, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Station"));
    setLocale(QLocale::c()); // numbers in the C locale (AGENTS.md §2)
    auto *layout = new QVBoxLayout(this);

    auto *form = new QFormLayout;
    m_call = new QLineEdit(QString::fromStdString(initial.location.call), this);
    m_call->setValidator(
        new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9/ ]{0,20}")), m_call));
    form->addRow(tr("&Callsign:"), m_call);
    layout->addLayout(form);

    auto *position = new QGroupBox(tr("Position"), this);
    auto *pos_form = new QFormLayout(position);
    m_by_loc = new QRadioButton(tr("By &locator"), position);
    m_loc = new QLineEdit(QString::fromStdString(initial.location.loc), position);
    m_loc->setValidator(
        new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9]{0,10}")), m_loc));
    m_loc->setPlaceholderText(tr("e.g. KO24PR"));
    pos_form->addRow(m_by_loc, m_loc);
    m_by_pos = new QRadioButton(tr("By &position"), position);
    auto *latlon = new QHBoxLayout;
    m_lat = new QDoubleSpinBox(position);
    m_lat->setRange(-90.0, 90.0);
    m_lat->setDecimals(6);
    m_lat->setSuffix(QStringLiteral("°"));
    m_lon = new QDoubleSpinBox(position);
    m_lon->setRange(-180.0, 180.0);
    m_lon->setDecimals(6);
    m_lon->setSuffix(QStringLiteral("°"));
    m_lat->setValue(initial.location.position.lat_deg);
    m_lon->setValue(initial.location.position.lon_deg);
    latlon->addWidget(new QLabel(tr("Lat:"), position));
    latlon->addWidget(m_lat, 1);
    latlon->addWidget(new QLabel(tr("Lon:"), position));
    latlon->addWidget(m_lon, 1);
    m_pos_loc = new QLabel(position);
    latlon->addWidget(m_pos_loc);
    pos_form->addRow(m_by_pos, latlon);
    layout->addWidget(position);
    const bool by_user = initial.location.source == stations::GeoSource::FromUser;
    (by_user ? m_by_pos : m_by_loc)->setChecked(true);

    // per-band equipment
    m_table = new QTableWidget(static_cast<int>(bands::kAll.size()), 3, this);
    m_table->setHorizontalHeaderLabels({tr("Antenna height"), tr("Antenna gain"), tr("Power")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    int row = 0;
    for (const Band band : bands::kAll) {
        m_table->setVerticalHeaderItem(row, new QTableWidgetItem(QString::fromLatin1(bands::label(band))));
        stations::Qrv q = stations::defaultQrv({}, {}, band);
        const auto given = std::ranges::find(initial.qrvs, band, &stations::Qrv::band);
        if (given != initial.qrvs.end()) {
            q = *given;
            m_initial_bands.push_back(band);
        }
        Row r{.height = spinBox(0.0, 1000.0, tr(" m"), m_table),
              .gain = spinBox(-20.0, 80.0, tr(" dBi"), m_table),
              .power = spinBox(0.0, 100000.0, tr(" W"), m_table)};
        r.height->setValue(q.antenna_height_m);
        r.gain->setValue(q.antenna_gain_dbi);
        r.power->setValue(q.power_w);
        m_table->setCellWidget(row, 0, r.height);
        m_table->setCellWidget(row, 1, r.gain);
        m_table->setCellWidget(row, 2, r.power);
        m_rows.emplace(band, r);
        ++row;
    }
    layout->addWidget(m_table, 1);

    m_error = new QLabel(this);
    m_error->setTextFormat(Qt::PlainText);
    QPalette pal = m_error->palette();
    pal.setColor(QPalette::WindowText, Qt::darkRed);
    m_error->setPalette(pal);
    layout->addWidget(m_error);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(m_buttons, &QDialogButtonBox::accepted, this, [this] {
        if (isInputValid())
            accept();
    });
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttons);

    connect(m_call, &QLineEdit::textChanged, this, &StationDialog::updateState);
    connect(m_loc, &QLineEdit::textChanged, this, [this] {
        syncFromLocator();
        updateState();
    });
    const auto pos_changed = [this] {
        syncFromPosition();
        updateState();
    };
    connect(m_lat, &QDoubleSpinBox::valueChanged, this, pos_changed);
    connect(m_lon, &QDoubleSpinBox::valueChanged, this, pos_changed);
    connect(m_by_loc, &QRadioButton::toggled, this, &StationDialog::updateState);

    if (by_user)
        syncFromPosition();
    else
        syncFromLocator();
    updateState();
    resize(520, 560);
}

QDoubleSpinBox *StationDialog::qrvBox(Band band, int column) const
{
    const auto it = m_rows.find(band);
    if (it == m_rows.end())
        return nullptr;
    switch (column) {
    case 0: return it->second.height;
    case 1: return it->second.gain;
    case 2: return it->second.power;
    default: return nullptr;
    }
}

bool StationDialog::isInputValid() const
{
    if (!callsign::isValid(toStd(m_call->text())))
        return false;
    if (m_by_loc->isChecked())
        return maidenhead::isValid(toStd(m_loc->text())) && m_loc->text().trimmed().size() >= 4;
    return true; // the spin boxes only allow valid coordinates
}

void StationDialog::updateState()
{
    const bool by_loc = m_by_loc->isChecked();
    m_loc->setEnabled(by_loc);
    m_lat->setEnabled(!by_loc);
    m_lon->setEnabled(!by_loc);

    QString error;
    if (!callsign::isValid(toStd(m_call->text())))
        error = tr("Enter a valid callsign.");
    else if (by_loc && !isInputValid())
        error = tr("Enter a Maidenhead locator of 4 to 10 characters.");
    m_error->setText(error);
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(error.isEmpty());
}

void StationDialog::syncFromLocator()
{
    if (!m_by_loc->isChecked())
        return;
    const std::string loc = toStd(m_loc->text());
    if (!maidenhead::isValid(loc))
        return;
    const auto p = maidenhead::toLatLon(loc);
    if (!p)
        return;
    const QSignalBlocker b1(m_lat);
    const QSignalBlocker b2(m_lon);
    m_lat->setValue(p->lat_deg);
    m_lon->setValue(p->lon_deg);
    m_pos_loc->clear();
}

void StationDialog::syncFromPosition()
{
    const auto loc = maidenhead::fromLatLon({.lat_deg = m_lat->value(), .lon_deg = m_lon->value()}, false, 3);
    m_pos_loc->setText(loc ? QString::fromStdString(*loc) : QString());
    if (!m_by_loc->isChecked() && loc) {
        const QSignalBlocker block(m_loc);
        m_loc->setText(QString::fromStdString(*loc));
    }
}

std::optional<StationData> StationDialog::station(stations::Timestamp now) const
{
    if (!isInputValid())
        return std::nullopt;
    const std::string call = toStd(m_call->text());
    const auto location = m_by_loc->isChecked()
                              ? stations::locationFromLoc(call, toStd(m_loc->text()), now)
                              : stations::locationFromPosition(
                                    call, {.lat_deg = m_lat->value(), .lon_deg = m_lon->value()}, now);
    if (!location)
        return std::nullopt;

    StationData out{.location = *location, .qrvs = {}};
    for (const auto &[band, row] : m_rows) {
        stations::Qrv q = stations::defaultQrv(location->call, location->loc, band);
        const bool is_default = row.height->value() == rounded(q.antenna_height_m) &&
                                row.gain->value() == rounded(q.antenna_gain_dbi) &&
                                row.power->value() == rounded(q.power_w);
        if (is_default && std::ranges::find(m_initial_bands, band) == m_initial_bands.end())
            continue;
        q.antenna_height_m = row.height->value();
        q.antenna_gain_dbi = row.gain->value();
        q.power_w = row.power->value();
        q.last_updated = now;
        out.qrvs.push_back(q);
    }
    return out;
}

} // namespace jetsked::gui
