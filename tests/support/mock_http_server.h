// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// A minimal HTTP/1.1 server on 127.0.0.1 for tests. It serves canned
// responses by path and records every request, so tests can check what a
// client sent (path, User-Agent). It runs in the test's thread and is served
// by whatever event loop the client code runs, so blocking clients that spin
// a local QEventLoop work too. Unit tests never touch the real network.

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <memory>
#include <utility>

namespace jetsked::test {

class MockHttpServer {
public:
    struct Response {
        int status = 200;
        QByteArray body;
        QList<std::pair<QByteArray, QByteArray>> headers;
    };

    struct Request {
        QByteArray method;
        QByteArray path;
        QMap<QByteArray, QByteArray> headers; ///< lower-case names
        QByteArray body;                      ///< POST body (Content-Length bytes)
    };

    MockHttpServer()
    {
        m_server.listen(QHostAddress::LocalHost);
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this] {
            while (QTcpSocket *s = m_server.nextPendingConnection())
                serve(s);
        });
    }

    [[nodiscard]] bool isListening() const { return m_server.isListening(); }

    /// http://127.0.0.1:<port>/ plus \p path.
    [[nodiscard]] QUrl url(const QString &path = {}) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(m_server.serverPort()).arg(path));
    }

    void set(const QByteArray &path, const Response &r) { m_routes.insert(path, r); }
    void set(const QByteArray &path, const QByteArray &body)
    {
        m_routes.insert(path, Response{200, body, {}});
    }
    void remove(const QByteArray &path) { m_routes.remove(path); }

    [[nodiscard]] const QList<Request> &requests() const { return m_requests; }
    void clearRequests() { m_requests.clear(); }
    [[nodiscard]] qsizetype count(const QByteArray &path) const
    {
        qsizetype n = 0;
        for (const Request &r : m_requests)
            n += r.path == path ? 1 : 0;
        return n;
    }

private:
    void serve(QTcpSocket *s)
    {
        QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        const auto buffer = std::make_shared<QByteArray>();
        QObject::connect(s, &QTcpSocket::readyRead, s, [this, s, buffer] {
            *buffer += s->readAll();
            const qsizetype end = buffer->indexOf("\r\n\r\n");
            if (end < 0)
                return;
            const QList<QByteArray> lines = buffer->left(end).split('\n');
            Request req;
            const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
            req.method = first.value(0);
            req.path = first.value(1);
            for (qsizetype i = 1; i < lines.size(); ++i) {
                const qsizetype colon = lines[i].indexOf(':');
                if (colon > 0)
                    req.headers.insert(lines[i].left(colon).trimmed().toLower(),
                                       lines[i].mid(colon + 1).trimmed());
            }
            // wait for the whole body
            const qsizetype length = req.headers.value("content-length", "0").toLongLong();
            if (buffer->size() < end + 4 + length)
                return;
            req.body = buffer->mid(end + 4, length);
            buffer->clear();
            m_requests.push_back(req);

            // the exact path, else the path without its query string
            auto it = m_routes.constFind(req.path);
            if (it == m_routes.cend())
                it = m_routes.constFind(req.path.left(req.path.indexOf('?')));
            const Response r = it != m_routes.cend() ? *it : Response{404, "not found", {}};
            QByteArray out = "HTTP/1.1 " + QByteArray::number(r.status) + " X\r\n";
            for (const auto &[k, v] : r.headers)
                out += k + ": " + v + "\r\n";
            out += "Content-Length: " + QByteArray::number(r.body.size()) + "\r\nConnection: close\r\n\r\n";
            out += r.body;
            s->write(out);
            s->disconnectFromHost();
        });
    }

    QTcpServer m_server;
    QMap<QByteArray, Response> m_routes;
    QList<Request> m_requests;
};

} // namespace jetsked::test
