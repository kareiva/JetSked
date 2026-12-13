// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/net/kst/client.h"

#include "jetsked/net/logging.h"

#include <QTcpSocket>

#include <algorithm>
#include <utility>

namespace jetsked::net::kst {

namespace {

/// Messages remembered to drop the history the server replays again after
/// a reconnect.
constexpr qsizetype kSeenMax = 5000;
/// Longest line accepted from the server; anything longer is dropped.
constexpr qsizetype kMaxLine = qsizetype{64} * 1024;

QString keyOf(const ChatLine &l)
{
    return QString::number(l.time_utc.toSecsSinceEpoch()) + u'|' + l.call + u'|' + l.to + u'|' + l.text;
}

int ms(std::chrono::milliseconds d)
{
    return static_cast<int>(std::clamp<std::chrono::milliseconds::rep>(
        d.count(), 0, std::chrono::milliseconds::rep{24} * 3600 * 1000));
}

} // namespace

Client::Client(QObject *parent) : QObject(parent)
{
    m_login_timer.setSingleShot(true);
    m_handshake_timer.setSingleShot(true);
    m_reconnect_timer.setSingleShot(true);
    connect(&m_login_timer, &QTimer::timeout, this, &Client::sendLogin);
    connect(&m_handshake_timer, &QTimer::timeout, this,
            [this] { scheduleReconnect(tr("The ON4KST server did not complete the login.")); });
    connect(&m_reconnect_timer, &QTimer::timeout, this, &Client::openSocket);
    connect(&m_alive_timer, &QTimer::timeout, this, &Client::checkAlive);
    m_users_timer.setSingleShot(true);
    connect(&m_users_timer, &QTimer::timeout, this, [this] { emitUsers(true); });
}

Client::~Client()
{
    m_wanted = false;
    closeSocket();
}

void Client::start(const Config &config)
{
    m_config = config;
    m_config.call = m_config.call.trimmed().toUpper();
    m_wanted = true;
    m_attempt = 0;
    m_reconnect_timer.stop();
    closeSocket();
    openSocket();
}

void Client::stop()
{
    m_wanted = false;
    m_reconnect_timer.stop();
    closeSocket();
    m_roster.clear();
    emitUsers(true);
    setState(State::Offline);
}

void Client::send(const QString &text)
{
    if (m_state != State::Online) {
        Q_EMIT sendFailed(tr("Not connected to the ON4KST chat."));
        return;
    }
    const auto frame = messageFrame(m_config.category, text);
    if (!frame) {
        Q_EMIT sendFailed(frame.error().message);
        return;
    }
    write(*frame);
}

void Client::setState(State s, const QString &detail)
{
    if (s == m_state && detail.isEmpty())
        return;
    m_state = s;
    Q_EMIT stateChanged(s, detail);
}

void Client::openSocket()
{
    if (!m_wanted)
        return;
    closeSocket();
    m_roster = Roster(m_config.category, m_config.call);
    m_buffer.clear();
    m_login_sent = false;
    m_probe_sent = false;
    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected, this, &Client::onConnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &Client::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this, &Client::onDisconnected);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &Client::onError);
    setState(State::Connecting);
    qCInfo(jetsked_net).noquote() << "ON4KST: connecting to" << m_config.host << m_config.port << "as"
                                  << m_config.call << "room" << m_config.category;
    m_handshake_timer.start(ms(m_config.handshake_timeout));
    m_socket->connectToHost(m_config.host, m_config.port);
}

void Client::closeSocket()
{
    m_login_timer.stop();
    m_handshake_timer.stop();
    m_alive_timer.stop();
    if (!m_socket)
        return;
    QTcpSocket *s = std::exchange(m_socket, nullptr);
    s->disconnect(this);
    s->abort();
    s->deleteLater();
}

void Client::onConnected()
{
    m_last_rx = std::chrono::steady_clock::now();
    setState(State::LoggingIn);
    // the server greets with a login prompt; log in then, or after a pause
    m_login_timer.start(ms(m_config.login_fallback));
    m_alive_timer.start(std::max(1000, ms(m_config.probe_after) / 3));
}

void Client::sendLogin()
{
    if (!m_socket || m_login_sent)
        return;
    m_login_timer.stop();
    const auto frame = loginFrame(m_config.call, m_config.password, m_config.category, m_config.client_name,
                                  m_last_epoch > 0 ? m_last_epoch - 1 : 0);
    if (!frame) {
        m_wanted = false;
        closeSocket();
        setState(State::Offline, frame.error().message);
        return;
    }
    m_login_sent = true;
    write(*frame);
}

void Client::write(const QByteArray &frame)
{
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState)
        m_socket->write(frame);
}

void Client::onReadyRead()
{
    if (!m_socket)
        return;
    m_last_rx = std::chrono::steady_clock::now();
    m_probe_sent = false;
    m_buffer += m_socket->readAll();
    qsizetype start = 0;
    for (qsizetype nl = m_buffer.indexOf('\n'); nl >= 0; nl = m_buffer.indexOf('\n', start)) {
        QByteArray raw = m_buffer.mid(start, nl - start);
        start = nl + 1;
        if (raw.endsWith('\r'))
            raw.chop(1);
        const QString line = QString::fromUtf8(raw);
        handle(parseLine(line), line);
        if (!m_socket)
            return; // handle() closed the connection
    }
    m_buffer.remove(0, start);
    if (m_buffer.size() > kMaxLine)
        m_buffer.clear();
    // a prompt without a line ending ("login: ")
    if (!m_login_sent && m_buffer.toLower().contains("login"))
        sendLogin();
}

void Client::handle(const Event &e, const QString &raw)
{
    if (std::holds_alternative<event::Probe>(e)) {
        write(probeAnswerFrame());
        return;
    }
    if (const auto *rejected = std::get_if<event::LoginRejected>(&e)) {
        qCWarning(jetsked_net).noquote() << "ON4KST: login rejected:" << rejected->reason;
        m_wanted = false; // a wrong password does not get better by retrying
        closeSocket();
        m_roster.clear();
        emitUsers(true);
        setState(State::Offline, rejected->reason);
        return;
    }
    if (std::holds_alternative<event::LoginAccepted>(e)) {
        m_handshake_timer.stop();
        m_attempt = 0;
        write(settingsDoneFrame(m_config.category));
        qCInfo(jetsked_net) << "ON4KST: logged in";
        setState(State::Online);
        return;
    }
    if (const auto *m = std::get_if<event::Message>(&e)) {
        const ChatLine &l = m->line;
        if (l.category != m_config.category)
            return;
        m_last_epoch = std::max(m_last_epoch, l.time_utc.toSecsSinceEpoch());
        const QString key = keyOf(l);
        if (m_seen.contains(key))
            return;
        if (m_seen.size() >= kSeenMax)
            m_seen.clear(); // rare; at worst one replayed line shows twice
        m_seen.insert(key);
        Q_EMIT messageReceived(l);
        return;
    }
    if (std::holds_alternative<event::Other>(e)) {
        if (!m_login_sent && raw.contains(u"login", Qt::CaseInsensitive))
            sendLogin();
        return;
    }
    if (std::holds_alternative<event::UserListEnd>(e))
        emitUsers(true); // the whole list is there: show it now
    else if (m_roster.apply(e))
        emitUsers();
}

void Client::emitUsers(bool now)
{
    if (!now) {
        if (!m_users_timer.isActive())
            m_users_timer.start(ms(m_config.users_interval));
        return;
    }
    m_users_timer.stop();
    Q_EMIT usersChanged(m_roster.users());
}

void Client::checkAlive()
{
    if (!m_socket)
        return;
    const auto quiet = std::chrono::steady_clock::now() - m_last_rx;
    if (quiet >= m_config.stale_after) {
        scheduleReconnect(tr("The ON4KST server stopped answering."));
        return;
    }
    if (quiet >= m_config.probe_after && !m_probe_sent && m_state == State::Online) {
        m_probe_sent = true;
        write(probeFrame());
    }
}

void Client::onDisconnected()
{
    scheduleReconnect(tr("The ON4KST server closed the connection."));
}

void Client::onError(QAbstractSocket::SocketError error)
{
    if (error == QAbstractSocket::RemoteHostClosedError)
        return; // disconnected() follows
    scheduleReconnect(m_socket ? m_socket->errorString() : QString());
}

void Client::scheduleReconnect(const QString &reason)
{
    closeSocket();
    m_roster.clear();
    emitUsers(true);
    if (!m_wanted) {
        setState(State::Offline, reason);
        return;
    }
    const auto &delays = m_config.reconnect_delays;
    const auto delay =
        delays.empty() ? std::chrono::milliseconds{5000} : delays[std::min(m_attempt, delays.size() - 1)];
    ++m_attempt;
    qCInfo(jetsked_net).noquote() << "ON4KST:" << reason << "- reconnecting in" << delay.count() << "ms";
    setState(State::Reconnecting, reason);
    m_reconnect_timer.start(ms(delay));
}

} // namespace jetsked::net::kst
