// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/rotator_controller.h"

#include <QAction>
#include <QCheckBox>
#include <QColor>
#include <QPalette>
#include <QSignalBlocker>

#include <utility>

namespace jetsked::gui {

namespace {

QString degrees(double v)
{
    return QString::number(v, 'f', 1); // C locale
}

/// \p text ending in a full stop ("Connection refused" → "Connection refused.").
QString sentence(const QString &text)
{
    const QString t = text.trimmed();
    return t.isEmpty() || t.endsWith(u'.') ? t : t + u'.';
}

} // namespace

RotatorController::RotatorController(QObject *parent) : QObject(parent), m_clock([] { return Clock::now(); })
{
    m_client = new cat::RotctldClient;
    m_client->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_client, &QObject::deleteLater);
    connect(m_client, &cat::RotctldClient::stateChanged, this, &RotatorController::onClientState);
    connect(m_client, &cat::RotctldClient::positionSent, this, [this](double az_deg, double el_deg) {
        m_acknowledged = cat::RotatorPosition{.az_deg = az_deg, .el_deg = el_deg};
        m_refused.clear();
        syncWidgets();
    });
    connect(m_client, &cat::RotctldClient::commandFailed, this, [this](int, const QString &text) {
        if (text != m_refused)
            Q_EMIT message(tr("Rotor tracking: %1").arg(text));
        m_refused = text;
        syncWidgets();
    });
    m_thread.setObjectName(QStringLiteral("jetsked-rotator"));
    m_thread.start();
}

RotatorController::~RotatorController()
{
    m_thread.quit(); // the client is deleted with it and drops the connection
    m_thread.wait();
}

void RotatorController::bind(QCheckBox *box, QAction *action)
{
    m_box = box;
    m_action = action;
    if (m_box)
        connect(m_box, &QCheckBox::toggled, this, &RotatorController::setEnabled);
    if (m_action) {
        m_action->setCheckable(true);
        connect(m_action, &QAction::toggled, this, &RotatorController::setEnabled);
    }
    syncWidgets();
}

void RotatorController::applySettings(const Settings &settings)
{
    cat::RotctldClient::Config c = m_config;
    c.host = settings.rotator_host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1")
                                                       : settings.rotator_host.trimmed();
    c.port = settings.rotator_port;
    const bool reconnect = c.host != m_config.host || c.port != m_config.port;
    m_config = std::move(c);
    const cat::RotatorPolicy::Config pc{.interval = std::chrono::seconds{settings.rotator_interval_s},
                                        .min_angle_deg = settings.rotator_min_angle_deg,
                                        .has_elevation = settings.rotator_elevation};
    const bool resend = pc != m_policy.config();
    m_policy.setConfig(pc);
    if (isEnabled() && reconnect)
        startClient();
    if (isEnabled() && (reconnect || resend))
        send(m_policy.setEnabled(true, m_clock())); // the elevation axis may have changed
    syncWidgets();
}

void RotatorController::setClock(std::function<Clock::time_point()> clock)
{
    m_clock = std::move(clock);
}

void RotatorController::setEnabled(bool on)
{
    if (on == isEnabled()) {
        syncWidgets();
        return;
    }
    const auto position = m_policy.setEnabled(on, m_clock());
    m_acknowledged.reset();
    m_refused.clear();
    m_detail.clear();
    m_error_shown = false;
    if (on) {
        startClient();
        send(position);
    } else {
        QMetaObject::invokeMethod(m_client, &cat::RotctldClient::stop, Qt::QueuedConnection);
    }
    syncWidgets();
    Q_EMIT stateChanged();
}

void RotatorController::startClient()
{
    QMetaObject::invokeMethod(
        m_client, [client = m_client, config = m_config] { client->start(config); }, Qt::QueuedConnection);
}

void RotatorController::setDxBearing(std::optional<double> az_deg)
{
    send(m_policy.setDx(az_deg, m_clock()));
}

void RotatorController::setPlane(const std::string &id, double az_deg, double el_deg)
{
    send(m_policy.setPlane(id, az_deg, el_deg, m_clock()));
}

void RotatorController::clearPlane()
{
    send(m_policy.clearPlane(m_clock()));
}

void RotatorController::send(const std::optional<cat::RotatorPosition> &position)
{
    if (!position)
        return;
    QMetaObject::invokeMethod(
        m_client, [client = m_client, p = *position] { client->setPosition(p.az_deg, p.el_deg); },
        Qt::QueuedConnection);
}

void RotatorController::onClientState(cat::RotctldClient::State state, const QString &detail)
{
    using State = cat::RotctldClient::State;
    const State before = std::exchange(m_state, state);
    if (!isEnabled()) {
        // the answer to stop(), or a late state from before it
        m_state = State::Off;
        syncWidgets();
        return;
    }
    if (state == State::Connected) {
        m_detail.clear();
        if (before != State::Connected)
            Q_EMIT message(tr("Rotor tracking: connected to rotctld at %1.").arg(address()));
        m_error_shown = false;
    } else if (state == State::Reconnecting) {
        m_detail = detail;
        // once per failure, not at every attempt to reconnect
        if (!m_error_shown)
            Q_EMIT message(tr("Rotor tracking: no connection to rotctld at %1. %2 Retrying.")
                               .arg(address(), sentence(detail)));
        m_error_shown = true;
    }
    syncWidgets();
    Q_EMIT stateChanged();
}

QString RotatorController::address() const
{
    return m_config.host.contains(u':') ? QStringLiteral("[%1]:%2").arg(m_config.host).arg(m_config.port)
                                        : QStringLiteral("%1:%2").arg(m_config.host).arg(m_config.port);
}

QString RotatorController::statusText() const
{
    using State = cat::RotctldClient::State;
    QString text = tr("Point the antenna at the DX station, or at the tracked plane while one is tracked, "
                      "through hamlib rotctld at %1 (Settings ▸ Options ▸ Hamlib).")
                       .arg(address());
    if (!isEnabled())
        return text;
    text += u'\n';
    switch (m_state) {
    case State::Off:
    case State::Connecting: text += tr("Connecting to rotctld…"); break;
    case State::Connected:
        text += m_acknowledged ? tr("Connected; antenna sent to az %1°, el %2°.")
                                     .arg(degrees(m_acknowledged->az_deg), degrees(m_acknowledged->el_deg))
                               : tr("Connected.");
        break;
    case State::Reconnecting: text += tr("No connection. %1 Retrying.").arg(sentence(m_detail)); break;
    }
    if (!m_refused.isEmpty())
        text += u'\n' + m_refused;
    return text;
}

void RotatorController::syncWidgets()
{
    const bool on = isEnabled();
    const QString tip = statusText();
    const bool trouble = on && (m_state == cat::RotctldClient::State::Reconnecting || !m_refused.isEmpty());
    if (m_box) {
        const QSignalBlocker block(m_box);
        m_box->setChecked(on);
        m_box->setToolTip(tip);
        // a problem shows on the switch itself, not only in its tooltip
        if (trouble) {
            QPalette pal = m_box->palette();
            pal.setColor(QPalette::WindowText, QColor(Qt::darkRed));
            m_box->setPalette(pal);
        } else {
            m_box->setPalette(QPalette()); // inherit the window's again
        }
    }
    if (m_action) {
        const QSignalBlocker block(m_action);
        m_action->setChecked(on);
        m_action->setToolTip(tip);
        m_action->setStatusTip(tip.section(u'\n', 0, 0));
    }
}

} // namespace jetsked::gui
