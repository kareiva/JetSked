// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/cat/rotctld_client.h"

#include "jetsked/cat/logging.h"

#include <QTcpSocket>

#include <algorithm>
#include <cmath>
#include <utility>

namespace jetsked::cat {

namespace {

/// Longest line accepted from rotctld; anything longer is dropped.
constexpr qsizetype kMaxLine = 4096;

int ms(std::chrono::milliseconds d)
{
    return static_cast<int>(std::clamp<std::chrono::milliseconds::rep>(
        d.count(), 0, std::chrono::milliseconds::rep{24} * 3600 * 1000));
}

} // namespace

QByteArray RotctldClient::setPositionCommand(double az_deg, double el_deg)
{
    // round first, so that 359.999 is sent as 0.00 and not as 360.00
    const double az = normalizedAzimuthDeg(std::round(normalizedAzimuthDeg(az_deg) * 100.0) / 100.0);
    const double el = std::isfinite(el_deg) ? std::clamp(el_deg, 0.0, 90.0) : 0.0;
    // QByteArray::number always uses the C locale
    return "P " + QByteArray::number(az, 'f', 2) + ' ' + QByteArray::number(el, 'f', 2) + '\n';
}

RotctldClient::RotctldClient(QObject *parent) : QObject(parent)
{
    m_timeout_timer.setSingleShot(true);
    m_reconnect_timer.setSingleShot(true);
    connect(&m_timeout_timer, &QTimer::timeout, this, [this] {
        scheduleReconnect(m_state == State::Connected ? tr("rotctld did not answer.")
                                                      : tr("The connection to rotctld timed out."));
    });
    connect(&m_reconnect_timer, &QTimer::timeout, this, &RotctldClient::openSocket);
}

RotctldClient::~RotctldClient()
{
    m_wanted = false;
    closeSocket();
}

void RotctldClient::start(const Config &config)
{
    m_config = config;
    m_config.host = m_config.host.trimmed();
    m_wanted = true;
    m_attempt = 0;
    m_pending.reset();
    m_in_flight.reset();
    m_reconnect_timer.stop();
    closeSocket();
    openSocket();
}

void RotctldClient::stop()
{
    m_wanted = false;
    m_reconnect_timer.stop();
    m_pending.reset();
    m_in_flight.reset();
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState) {
        m_socket->write("q\n"); // rotctld closes its end
        m_socket->flush();
    }
    closeSocket();
    setState(State::Off);
}

void RotctldClient::setPosition(double az_deg, double el_deg)
{
    m_pending = RotatorPosition{.az_deg = az_deg, .el_deg = el_deg};
    flush();
}

void RotctldClient::setState(State s, const QString &detail)
{
    if (s == m_state && detail.isEmpty())
        return;
    m_state = s;
    Q_EMIT stateChanged(s, detail);
}

void RotctldClient::openSocket()
{
    if (!m_wanted)
        return;
    closeSocket();
    m_buffer.clear();
    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected, this, &RotctldClient::onConnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &RotctldClient::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this,
            [this] { scheduleReconnect(tr("rotctld closed the connection.")); });
    connect(m_socket, &QTcpSocket::errorOccurred, this, &RotctldClient::onError);
    setState(State::Connecting);
    qCInfo(jetsked_cat).noquote() << "rotctld: connecting to" << m_config.host << m_config.port;
    m_timeout_timer.start(ms(m_config.connect_timeout));
    m_socket->connectToHost(m_config.host, m_config.port);
}

void RotctldClient::closeSocket()
{
    m_timeout_timer.stop();
    if (!m_socket)
        return;
    QTcpSocket *s = std::exchange(m_socket, nullptr);
    s->disconnect(this);
    s->abort(); // stop() has flushed its "q" to the system already
    s->deleteLater();
}

void RotctldClient::onConnected()
{
    m_timeout_timer.stop();
    m_attempt = 0;
    qCInfo(jetsked_cat) << "rotctld: connected";
    setState(State::Connected);
    flush();
}

void RotctldClient::flush()
{
    if (!m_socket || m_state != State::Connected || m_in_flight || !m_pending.has_value())
        return;
    const RotatorPosition next = m_pending.value_or(RotatorPosition{});
    m_pending.reset();
    m_in_flight = next;
    const QByteArray command = setPositionCommand(next.az_deg, next.el_deg);
    qCDebug(jetsked_cat).noquote() << "rotctld: >" << command.trimmed();
    m_socket->write(command);
    m_timeout_timer.start(ms(m_config.reply_timeout));
}

void RotctldClient::onReadyRead()
{
    if (!m_socket)
        return;
    m_buffer += m_socket->readAll();
    qsizetype start = 0;
    for (qsizetype nl = m_buffer.indexOf('\n'); nl >= 0; nl = m_buffer.indexOf('\n', start)) {
        const QByteArray line = m_buffer.mid(start, nl - start).trimmed();
        start = nl + 1;
        handleLine(line);
        if (!m_socket)
            return; // the connection was closed meanwhile
    }
    m_buffer.remove(0, start);
    if (m_buffer.size() > kMaxLine)
        m_buffer.clear();
}

void RotctldClient::handleLine(const QByteArray &line)
{
    // the default protocol answers a set command with "RPRT <n>" only
    if (!line.startsWith("RPRT"))
        return;
    bool ok = false;
    const int code = line.mid(4).trimmed().toInt(&ok);
    if (!ok || !m_in_flight)
        return;
    m_timeout_timer.stop();
    const RotatorPosition sent = *std::exchange(m_in_flight, std::nullopt);
    if (code == 0) {
        Q_EMIT positionSent(normalizedAzimuthDeg(sent.az_deg), std::clamp(sent.el_deg, 0.0, 90.0));
    } else {
        const QString message =
            tr("rotctld refused %1 (hamlib error %2).")
                .arg(QString::fromLatin1(setPositionCommand(sent.az_deg, sent.el_deg).trimmed()))
                .arg(code);
        qCWarning(jetsked_cat).noquote() << "rotctld:" << message;
        Q_EMIT commandFailed(code, message);
    }
    flush();
}

void RotctldClient::onError(QAbstractSocket::SocketError error)
{
    if (error == QAbstractSocket::RemoteHostClosedError)
        return; // disconnected() follows
    scheduleReconnect(m_socket ? m_socket->errorString() : QString());
}

void RotctldClient::scheduleReconnect(const QString &reason)
{
    closeSocket();
    // the position on its way may not have arrived: send it again, unless a newer one waits
    if (m_in_flight && !m_pending)
        m_pending = m_in_flight;
    m_in_flight.reset();
    if (!m_wanted) {
        setState(State::Off, reason);
        return;
    }
    const auto &delays = m_config.reconnect_delays;
    const auto delay =
        delays.empty() ? std::chrono::milliseconds{5000} : delays[std::min(m_attempt, delays.size() - 1)];
    ++m_attempt;
    qCInfo(jetsked_cat).noquote() << "rotctld:" << reason << "- reconnecting in" << delay.count() << "ms";
    setState(State::Reconnecting, reason);
    m_reconnect_timer.start(ms(delay));
}

} // namespace jetsked::cat
