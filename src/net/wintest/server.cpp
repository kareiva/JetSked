// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/net/wintest/server.h"

#include "jetsked/net/logging.h"

#include <QNetworkDatagram>

#include <chrono>

namespace jetsked::net::wintest {

Server::Server(Config config, NearestService service, QObject *parent)
    : QObject(parent), m_config(std::move(config)), m_service(std::move(service)),
      m_dispatcher(m_config.dispatcher, *this), m_socket(this)
{
    connect(&m_socket, &QUdpSocket::readyRead, this, &Server::readPending);
}

Server::~Server() = default;

Result<void> Server::start()
{
    // several programs on one host share the Win-Test port, as upstream's
    // ReuseAddress allowed
    if (!m_socket.bind(m_config.listen_address, m_config.port,
                       QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint))
        return fail(QStringLiteral("cannot listen on UDP port %1: %2")
                        .arg(m_config.port)
                        .arg(m_socket.errorString()));
    qCInfo(jetsked_net).noquote() << "Win-Test server"
                                  << QString::fromStdString(m_config.dispatcher.server_name)
                                  << "listening on UDP port" << m_socket.localPort();
    return {};
}

void Server::stop()
{
    m_socket.close();
}

quint16 Server::port() const
{
    return m_socket.localPort();
}

void Server::send(const Message &m)
{
    const QByteArray frame = encode(m);
    if (frame.isEmpty())
        return;
    const quint16 port = m_config.reply_port.value_or(m_config.port);
    if (m_socket.writeDatagram(frame, m_config.reply_address, port) < 0)
        qCWarning(jetsked_net).noquote()
            << "cannot send" << QString::fromLatin1(name(m.id)) << ":" << m_socket.errorString();
}

void Server::readPending()
{
    while (m_socket.hasPendingDatagrams()) {
        const QNetworkDatagram d = m_socket.receiveDatagram(4096);
        const auto decoded = decode(d.data());
        if (!decoded) {
            qCDebug(jetsked_net) << "ignoring malformed frame from" << d.senderAddress().toString();
            continue;
        }
        const auto reply = m_dispatcher.handle(decoded->message, std::chrono::system_clock::now());
        if (reply) {
            send(*reply);
            Q_EMIT nearestSent(*reply);
        }
    }
}

Result<std::vector<NearestEntry>> Server::setPath(const PathQuery &query)
{
    auto r = m_service.nearest(query, std::chrono::system_clock::now());
    if (!r)
        return std::unexpected(r.error());
    return nearestEntries(r->planes);
}

void Server::showPath(const PathQuery &query)
{
    Q_EMIT showPathRequested(query);
}

void Server::replaceWatchlist(const std::vector<WatchItem> &items)
{
    Q_EMIT watchlistReplaced(items);
}

void Server::addWatch(const std::vector<WatchItem> &items)
{
    Q_EMIT watchAdded(items);
}

void Server::removeWatch(const std::optional<std::vector<std::string>> &calls)
{
    Q_EMIT watchRemoved(calls);
}

} // namespace jetsked::net::wintest
