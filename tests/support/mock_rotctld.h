// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// A fake hamlib rotctld on 127.0.0.1 for tests, speaking its TCP "default
// protocol": "P <az> <el>" sets the position (answered "RPRT <n>"), "p"
// returns it (two lines), "S" stops (answered "RPRT 0"), "q" closes the
// connection. It records every command line it receives and can be told to
// refuse positions, stay silent or drop its connections. It runs in the
// test's thread and is served by the test's event loop; the client under
// test may live in another thread. Unit tests never touch the real network.

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>

namespace jetsked::test {

class MockRotctld {
public:
    MockRotctld() { listen(); }
    /// Listen on \p port (0: any free port), e.g. again after close().
    bool listen(quint16 port = 0)
    {
        if (!m_server.listen(QHostAddress::LocalHost, port))
            return false;
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this] {
            while (QTcpSocket *s = m_server.nextPendingConnection())
                serve(s);
        });
        return true;
    }

    [[nodiscard]] bool isListening() const { return m_server.isListening(); }
    [[nodiscard]] quint16 port() const { return m_server.serverPort(); }

    /// Every command line received, without the line end.
    [[nodiscard]] const QList<QByteArray> &commands() const { return m_commands; }
    /// Only the "P ..." lines.
    [[nodiscard]] QList<QByteArray> positions() const
    {
        QList<QByteArray> out;
        for (const QByteArray &c : m_commands)
            if (c.startsWith("P "))
                out.push_back(c);
        return out;
    }
    void clear() { m_commands.clear(); }
    [[nodiscard]] int connections() const { return m_connections; }
    [[nodiscard]] int openConnections() const
    {
        int n = 0;
        for (const auto &s : m_sockets)
            n += s && s->state() == QAbstractSocket::ConnectedState ? 1 : 0;
        return n;
    }

    /// The RPRT code answered to "P" (0: done; hamlib errors are negative).
    void setReplyCode(int code) { m_reply_code = code; }
    /// Swallow commands without answering (a hung rotctld).
    void setSilent(bool silent) { m_silent = silent; }

    /// Drop every open connection (rotctld restarted or crashed).
    void dropConnections()
    {
        for (const auto &s : m_sockets)
            if (s)
                s->abort();
        m_sockets.clear();
    }
    /// Stop listening and drop every connection.
    void close()
    {
        m_server.close();
        QObject::disconnect(&m_server, nullptr, nullptr, nullptr);
        dropConnections();
    }

private:
    void serve(QTcpSocket *s)
    {
        ++m_connections;
        m_sockets.push_back(s);
        m_buffer.clear(); // one client at a time
        QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        QObject::connect(s, &QTcpSocket::readyRead, s, [this, s] {
            m_buffer += s->readAll();
            for (qsizetype nl = m_buffer.indexOf('\n'); nl >= 0; nl = m_buffer.indexOf('\n')) {
                const QByteArray line = m_buffer.left(nl).trimmed();
                m_buffer.remove(0, nl + 1);
                m_commands.push_back(line);
                if (!answer(s, line))
                    return;
            }
        });
    }

    /// Answer one command; false if the connection was closed.
    bool answer(QTcpSocket *s, const QByteArray &line)
    {
        if (line == "q" || line == "Q") {
            s->disconnectFromHost();
            return false;
        }
        if (m_silent)
            return true;
        if (line.startsWith("P ")) {
            const QList<QByteArray> parts = line.split(' ');
            if (m_reply_code == 0 && parts.size() == 3) {
                m_az = parts[1];
                m_el = parts[2];
            }
            s->write("RPRT " + QByteArray::number(parts.size() == 3 ? m_reply_code : -1) + '\n');
        } else if (line == "p") {
            s->write(m_az + '\n' + m_el + '\n');
        } else if (line == "S") {
            s->write("RPRT 0\n");
        } else {
            s->write("RPRT -4\n"); // hamlib's "not implemented"
        }
        return true;
    }

    QTcpServer m_server;
    QList<QPointer<QTcpSocket>> m_sockets;
    QList<QByteArray> m_commands;
    QByteArray m_buffer;
    QByteArray m_az = "0.000000";
    QByteArray m_el = "0.000000";
    int m_reply_code = 0;
    bool m_silent = false;
    int m_connections = 0;
};

} // namespace jetsked::test
