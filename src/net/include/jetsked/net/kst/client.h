// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// An ON4KST chat client: logs in to one room, keeps its user list and
// passes the messages on. Lives in the thread that creates it, or the one it
// is moved to; run it in a worker thread (AGENTS.md §5) and call its slots
// with queued connections or QMetaObject::invokeMethod.
//
// The connection is plain TCP: ON4KST offers no TLS, so the password
// crosses the network unencrypted. The user starts every connection
// (docs/privacy.md, UX.md rule 14); after an unexpected drop the client
// reconnects on its own until stop().

#include "jetsked/net/kst/protocol.h"
#include "jetsked/net/kst/roster.h"

#include <QAbstractSocket>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include <chrono>
#include <memory>
#include <vector>

QT_BEGIN_NAMESPACE
class QTcpSocket;
QT_END_NAMESPACE

namespace jetsked::net::kst {

class Client : public QObject {
    Q_OBJECT
public:
    enum class State : std::uint8_t {
        Offline,     ///< not connected; after stop() or a rejected login
        Connecting,  ///< TCP connection under way
        LoggingIn,   ///< connected, login sent or about to be
        Online,      ///< logged in; users and messages arrive
        Reconnecting ///< the connection dropped; trying again after a pause
    };
    Q_ENUM(State)

    struct Config {
        QString host = QStringLiteral("www.on4kst.org");
        quint16 port = 23001;
        QString call;
        QString password; ///< never logged
        int category = 2;
        QString client_name = QStringLiteral("JetSked");
        /// Send the login this long after connecting if no prompt came.
        std::chrono::milliseconds login_fallback{2000};
        /// Give up a connection attempt that is not logged in after this.
        std::chrono::milliseconds handshake_timeout{45'000};
        /// Probe the server after this long without a line from it ...
        std::chrono::milliseconds probe_after{90'000};
        /// ... and drop the connection after this long.
        std::chrono::milliseconds stale_after{210'000};
        /// usersChanged() at most this often while users come and go (a
        /// room's list arrives as hundreds of frames); at once at its end.
        std::chrono::milliseconds users_interval{300};
        /// Pauses before reconnecting; the last one repeats.
        std::vector<std::chrono::milliseconds> reconnect_delays{
            std::chrono::seconds{5}, std::chrono::seconds{15}, std::chrono::seconds{30},
            std::chrono::seconds{60}};
    };

    explicit Client(QObject *parent = nullptr);
    ~Client() override;
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    [[nodiscard]] State state() const noexcept { return m_state; }

    /// Connect and log in with \p config, dropping any current connection.
    void start(const jetsked::net::kst::Client::Config &config);
    /// Disconnect and stay offline.
    void stop();
    /// Send a message (or a /command such as "/cq CALL text") to the room.
    void send(const QString &text);

Q_SIGNALS:
    /// \p detail: a human-readable reason (the server's login error, the
    /// socket error) or empty. Never contains the password.
    void stateChanged(jetsked::net::kst::Client::State state, const QString &detail);
    /// The room's users without our own call, sorted by call. Coalesced:
    /// at most every Config::users_interval, and at once at the end of the
    /// list and when the connection ends (then empty).
    void usersChanged(const std::vector<jetsked::net::kst::User> &users);
    /// A message, live or from the history replayed after login. Each
    /// message is passed on once, also across reconnects.
    void messageReceived(const jetsked::net::kst::ChatLine &line);
    /// send() refused the text (empty, '|', a line break) or we are offline.
    void sendFailed(const QString &reason);

private:
    void setState(State s, const QString &detail = {});
    void openSocket();
    void closeSocket();
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onError(QAbstractSocket::SocketError error);
    void handle(const Event &e, const QString &raw);
    void sendLogin();
    void write(const QByteArray &frame);
    void scheduleReconnect(const QString &reason);
    void checkAlive();
    /// usersChanged() soon (coalesced), or at once with \p now.
    void emitUsers(bool now = false);

    Config m_config;
    QTcpSocket *m_socket = nullptr;
    State m_state = State::Offline;
    Roster m_roster;
    QByteArray m_buffer;
    bool m_login_sent = false;
    bool m_probe_sent = false;
    bool m_wanted = false; ///< the user wants to be online
    std::size_t m_attempt = 0;
    qint64 m_last_epoch = 0; ///< newest message time seen: history to ask for on reconnect
    QSet<QString> m_seen;    ///< keys of messages already passed on
    // children, so that moveToThread() takes them along
    QTimer m_login_timer{this};
    QTimer m_handshake_timer{this};
    QTimer m_reconnect_timer{this};
    QTimer m_alive_timer{this};
    QTimer m_users_timer{this};
    std::chrono::steady_clock::time_point m_last_rx;
};

} // namespace jetsked::net::kst
