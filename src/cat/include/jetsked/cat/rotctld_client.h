// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// A client for hamlib's rotctld (rotator daemon), over its plain TCP
// "default protocol": "P <az> <el>\n" sets the position and is answered with
// "RPRT <n>\n" (0: done, negative: a hamlib error code).
//
// Lives in the thread that creates it, or the one it is moved to; run it in
// a worker thread (AGENTS.md §5) and call its slots with queued connections
// or QMetaObject::invokeMethod. Never blocks: connection attempts and
// replies are bounded by timers, and after a failure it reconnects with a
// growing pause until stop().
//
// Only the newest position matters: a position asked for while another is on
// its way, or while there is no connection, replaces any older one waiting,
// and is sent when rotctld has answered or the connection is back.
//
// The connection is made only when the user switches rotor tracking on
// (docs/privacy.md); it goes to the configured address, by default this
// computer.

#include "jetsked/cat/rotator_policy.h"

#include <QAbstractSocket>
#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTimer>

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

QT_BEGIN_NAMESPACE
class QTcpSocket;
QT_END_NAMESPACE

namespace jetsked::cat {

class RotctldClient : public QObject {
    Q_OBJECT
public:
    enum class State : std::uint8_t {
        Off,         ///< not wanted: before start() or after stop()
        Connecting,  ///< TCP connection under way
        Connected,   ///< positions are sent
        Reconnecting ///< the connection failed or dropped; trying again after a pause
    };
    Q_ENUM(State)

    /// rotctld's default TCP port.
    static constexpr quint16 kDefaultPort = 4533;

    struct Config {
        QString host = QStringLiteral("127.0.0.1");
        quint16 port = kDefaultPort;
        /// Give up a connection attempt after this.
        std::chrono::milliseconds connect_timeout{5000};
        /// Drop the connection if a command has no answer after this.
        std::chrono::milliseconds reply_timeout{5000};
        /// Pauses before reconnecting; the last one repeats.
        std::vector<std::chrono::milliseconds> reconnect_delays{
            std::chrono::seconds{1}, std::chrono::seconds{2}, std::chrono::seconds{5},
            std::chrono::seconds{10}, std::chrono::seconds{30}};
    };

    /// "P 123.40 0.00\n": azimuth normalised to [0, 360) and elevation clamped
    /// to [0, 90], two decimals, C locale.
    [[nodiscard]] static QByteArray setPositionCommand(double az_deg, double el_deg);

    explicit RotctldClient(QObject *parent = nullptr);
    ~RotctldClient() override;
    RotctldClient(const RotctldClient &) = delete;
    RotctldClient &operator=(const RotctldClient &) = delete;

    [[nodiscard]] State state() const noexcept { return m_state; }

    /// Connect to rotctld with \p config, dropping any current connection
    /// and any position not sent yet.
    void start(const jetsked::cat::RotctldClient::Config &config);
    /// Close the connection ("q") and stay off.
    void stop();
    /// Turn the rotator to \p az_deg / \p el_deg (see setPositionCommand).
    void setPosition(double az_deg, double el_deg);

Q_SIGNALS:
    /// \p detail: a human-readable reason (the socket error) or empty.
    void stateChanged(jetsked::cat::RotctldClient::State state, const QString &detail);
    /// rotctld accepted a position (RPRT 0).
    void positionSent(double az_deg, double el_deg);
    /// rotctld refused a position (a negative RPRT); \p code is hamlib's.
    void commandFailed(int code, const QString &message);

private:
    void setState(State s, const QString &detail = {});
    void openSocket();
    void closeSocket();
    void onConnected();
    void onReadyRead();
    void onError(QAbstractSocket::SocketError error);
    void handleLine(const QByteArray &line);
    void scheduleReconnect(const QString &reason);
    /// Send the waiting position if connected and nothing is on its way.
    void flush();

    Config m_config;
    QTcpSocket *m_socket = nullptr;
    State m_state = State::Off;
    QByteArray m_buffer;
    bool m_wanted = false; ///< the user wants the connection
    std::size_t m_attempt = 0;
    std::optional<RotatorPosition> m_pending;   ///< newest position not sent yet
    std::optional<RotatorPosition> m_in_flight; ///< sent, waiting for RPRT
    // children, so that moveToThread() takes them along
    QTimer m_timeout_timer{this}; ///< connection attempt or reply
    QTimer m_reconnect_timer{this};
};

} // namespace jetsked::cat
