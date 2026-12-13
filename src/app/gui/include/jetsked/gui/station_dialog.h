// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Edit a station: callsign, position (a Maidenhead locator, or latitude and
// longitude) and, per band, antenna height, gain and power. Rewrite of the
// station parts of AirScout/MapStationDlg.cs and OptionsDlg.cs. The dialog
// only edits values; the caller stores them (StationDatabase::put/putQrv) on
// its database thread. Stations stay local (docs/privacy.md).

#include "jetsked/core/band.h"
#include "jetsked/stations/station_db.h"

#include <QDialog>

#include <map>
#include <optional>
#include <vector>

QT_BEGIN_NAMESPACE
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QTableWidget;
QT_END_NAMESPACE

namespace jetsked::gui {

struct StationData {
    stations::Location location;
    std::vector<stations::Qrv> qrvs; ///< any subset of the bands
};

class StationDialog : public QDialog {
    Q_OBJECT
public:
    /// \p initial may be empty (a new station). Bands without a QRV row show
    /// upstream's defaults.
    explicit StationDialog(const StationData &initial, QWidget *parent = nullptr);

    /// Whether the callsign and position are valid (OK is enabled).
    [[nodiscard]] bool isInputValid() const;

    /// The edited station, or nullopt while the input is invalid. The QRV
    /// list holds the bands given initially plus every band whose values
    /// differ from the defaults; the locator of a station given by position
    /// has 6 characters.
    [[nodiscard]] std::optional<StationData>
    station(stations::Timestamp now = std::chrono::floor<std::chrono::seconds>(stations::Clock::now())) const;

    // For tests.
    [[nodiscard]] QLineEdit *callEdit() const noexcept { return m_call; }
    [[nodiscard]] QLineEdit *locatorEdit() const noexcept { return m_loc; }
    [[nodiscard]] QRadioButton *byLocatorButton() const noexcept { return m_by_loc; }
    [[nodiscard]] QRadioButton *byPositionButton() const noexcept { return m_by_pos; }
    [[nodiscard]] QDoubleSpinBox *latitudeBox() const noexcept { return m_lat; }
    [[nodiscard]] QDoubleSpinBox *longitudeBox() const noexcept { return m_lon; }
    /// Columns: 0 antenna height [m], 1 gain [dBi], 2 power [W]; one row per band.
    [[nodiscard]] QDoubleSpinBox *qrvBox(Band band, int column) const;

private:
    void updateState();
    void syncFromLocator();
    void syncFromPosition();

    struct Row {
        QDoubleSpinBox *height = nullptr;
        QDoubleSpinBox *gain = nullptr;
        QDoubleSpinBox *power = nullptr;
    };

    std::vector<Band> m_initial_bands;
    std::map<Band, Row> m_rows;
    QLineEdit *m_call = nullptr;
    QLineEdit *m_loc = nullptr;
    QRadioButton *m_by_loc = nullptr;
    QRadioButton *m_by_pos = nullptr;
    QDoubleSpinBox *m_lat = nullptr;
    QDoubleSpinBox *m_lon = nullptr;
    QLabel *m_pos_loc = nullptr;
    QLabel *m_error = nullptr;
    QTableWidget *m_table = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};

} // namespace jetsked::gui
