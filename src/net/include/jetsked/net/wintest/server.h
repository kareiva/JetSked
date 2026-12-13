// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once
// The Win-Test UDP server: listens on Server_Port (9872), answers frames
// addressed to Server_Name ("AS") and broadcasts its replies to the same
// port, as upstream's bw_WinTestReceive (MapDlg.cs ~7005) did.
//
// Lives in the thread that creates it; run it in a worker thread (AGENTS.md
// §5): ASSETPATH builds a propagation path, which can take a second.

#include "jetsked/net/nearest_service.h"
#include "jetsked/net/wintest/dispatcher.h"

#include <QHostAddress>
#include <QObject>
#include <QUdpSocket>

#include <memory>
#include <optional>

namespace jetsked::net::wintest {

class Server : public QObject, private Handler {
    Q_OBJECT
public:
    struct Config {
        DispatcherConfig dispatcher;
        QHostAddress listen_address = QHostAddress::AnyIPv4;
        quint16 port = 9872;
        /// Where replies go; upstream broadcast them to the same port.
        QHostAddress reply_address = QHostAddress::Broadcast;
        std::optional<quint16> reply_port; ///< default: \c port
    };

    Server(Config config, NearestService service, QObject *parent = nullptr);
    ~Server() override;
    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    /// Bind the socket. Fails with the socket's error text.
    [[nodiscard]] Result<void> start();
    void stop();
    /// The bound port (useful when \c port was 0).
    [[nodiscard]] quint16 port() const;

    /// Send rotator frames (or any other) to the reply address.
    void send(const Message &m);

Q_SIGNALS:
    /// After each handled ASSETPATH.
    void nearestSent(const jetsked::net::wintest::Message &reply);
    void showPathRequested(const jetsked::net::PathQuery &query);
    void watchlistReplaced(const std::vector<jetsked::net::wintest::WatchItem> &items);
    void watchAdded(const std::vector<jetsked::net::wintest::WatchItem> &items);
    void watchRemoved(const std::optional<std::vector<std::string>> &calls);

private:
    void readPending();
    Result<std::vector<NearestEntry>> setPath(const PathQuery &query) override;
    void showPath(const PathQuery &query) override;
    void replaceWatchlist(const std::vector<WatchItem> &items) override;
    void addWatch(const std::vector<WatchItem> &items) override;
    void removeWatch(const std::optional<std::vector<std::string>> &calls) override;

    Config m_config;
    NearestService m_service;
    Dispatcher m_dispatcher;
    QUdpSocket m_socket;
};

} // namespace jetsked::net::wintest
