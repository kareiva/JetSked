// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Rotor tracking in the window: one switch, shown as the path tool bar's
// "Rotor tracking" check box and as a menu action in the same state
// (UX.md rule 3), that points the antennas through hamlib rotctld.
//
// The window tells it the DX station's bearing and the tracked plane's look;
// cat::RotatorPolicy decides what to send, and cat::RotctldClient sends it
// from its own thread (AGENTS.md §5). The switch is off at every start and
// connects only when the user switches it on (UX.md rule 14).

#include "jetsked/cat/rotator_policy.h"
#include "jetsked/cat/rotctld_client.h"
#include "jetsked/core/settings.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QThread>

#include <chrono>
#include <functional>
#include <optional>
#include <string>

QT_BEGIN_NAMESPACE
class QAction;
class QCheckBox;
QT_END_NAMESPACE

namespace jetsked::gui {

class RotatorController : public QObject {
    Q_OBJECT
public:
    using Clock = cat::RotatorPolicy::Clock;

    explicit RotatorController(QObject *parent = nullptr);
    ~RotatorController() override;
    RotatorController(const RotatorController &) = delete;
    RotatorController &operator=(const RotatorController &) = delete;

    /// The two places of the switch; either may be null. Both show the
    /// state, and switching either switches both.
    void bind(QCheckBox *box, QAction *action);
    /// rotctld's address and the tracking options. Reconnects if they changed
    /// while rotor tracking is on.
    void applySettings(const Settings &settings);
    /// The time source; default Clock::now (tests pass their own).
    void setClock(std::function<Clock::time_point()> clock);

    void setEnabled(bool on);
    [[nodiscard]] bool isEnabled() const noexcept { return m_policy.isEnabled(); }

    /// The bearing from my station to the DX station; nullopt: none.
    void setDxBearing(std::optional<double> az_deg);
    /// The tracked plane \p id and its look from my station.
    void setPlane(const std::string &id, double az_deg, double el_deg);
    /// Plane tracking stopped: back to the DX station.
    void clearPlane();

    [[nodiscard]] const cat::RotatorPolicy &policy() const noexcept { return m_policy; }
    [[nodiscard]] cat::RotctldClient::State clientState() const noexcept { return m_state; }
    /// The switch's tooltip: what it does, and the connection's state.
    [[nodiscard]] QString statusText() const;

Q_SIGNALS:
    /// Something worth a status-bar message: connected, lost or refused.
    /// Repeated failures (each reconnect attempt) are not reported again.
    void message(const QString &text);
    /// The switch or the connection's state changed.
    void stateChanged();

private:
    void send(const std::optional<cat::RotatorPosition> &position);
    void startClient();
    void onClientState(cat::RotctldClient::State state, const QString &detail);
    void syncWidgets();
    [[nodiscard]] QString address() const;

    cat::RotatorPolicy m_policy;
    cat::RotctldClient::Config m_config;
    QThread m_thread;
    cat::RotctldClient *m_client = nullptr; ///< lives in m_thread
    cat::RotctldClient::State m_state = cat::RotctldClient::State::Off;
    QString m_detail;                                   ///< the last connection error
    QString m_refused;                                  ///< the last refused position, until one is accepted
    bool m_error_shown = false;                         ///< the current failure was reported once
    std::optional<cat::RotatorPosition> m_acknowledged; ///< the last position rotctld accepted
    QPointer<QCheckBox> m_box;
    QPointer<QAction> m_action;
    std::function<Clock::time_point()> m_clock;
};

} // namespace jetsked::gui
