// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// The ON4KST chat client: frame parsing and building, the user list, and
// the client against a fake server on 127.0.0.1 (never the real network).
// Calls are fake (XX0AAA style, docs/privacy.md rule 5).

#include "jetsked/net/kst/client.h"
#include "jetsked/net/kst/protocol.h"
#include "jetsked/net/kst/roster.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QHostAddress>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimeZone>

#include <chrono>
#include <functional>
#include <memory>
#include <vector>

using namespace jetsked::net::kst;
using namespace std::chrono_literals;
using namespace Qt::StringLiterals;

namespace {

/// Run the event loop until \p done or \p timeout.
bool waitFor(const std::function<bool()> &done, std::chrono::milliseconds timeout = 5s)
{
    const auto end = std::chrono::steady_clock::now() + timeout;
    while (!done()) {
        if (std::chrono::steady_clock::now() > end)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

/// A fake ON4KST server: records the lines it receives and lets the test
/// send lines to the client.
class FakeKst {
public:
    FakeKst()
    {
        REQUIRE(server.listen(QHostAddress::LocalHost));
        QObject::connect(&server, &QTcpServer::newConnection, [this] {
            while (QTcpSocket *s = server.nextPendingConnection()) {
                ++connections;
                peer = s;
                QObject::connect(s, &QTcpSocket::readyRead, [this, s] {
                    buffer += s->readAll();
                    for (qsizetype nl = buffer.indexOf("\r\n"); nl >= 0; nl = buffer.indexOf("\r\n")) {
                        received.push_back(QString::fromUtf8(buffer.left(nl)));
                        buffer.remove(0, nl + 2);
                    }
                });
            }
        });
    }
    void sendLine(const QString &line)
    {
        REQUIRE(peer);
        peer->write(line.toUtf8() + "\r\n");
        peer->flush();
    }
    [[nodiscard]] bool got(const QString &line) const
    {
        return std::ranges::find(received, line) != received.end();
    }

    QTcpServer server;
    QPointer<QTcpSocket> peer;
    QByteArray buffer;
    std::vector<QString> received;
    int connections = 0;
};

Client::Config configFor(const FakeKst &kst)
{
    Client::Config c;
    c.host = QStringLiteral("127.0.0.1");
    c.port = kst.server.serverPort();
    c.call = QStringLiteral("xx0aaa");
    c.password = QStringLiteral("se%1cret");
    c.category = 2;
    c.client_name = QStringLiteral("JetSked test");
    c.login_fallback = 50ms;
    c.reconnect_delays = {50ms};
    return c;
}

} // namespace

TEST_CASE("ON4KST frames are parsed", "[kst]")
{
    SECTION("login status")
    {
        CHECK(std::holds_alternative<event::LoginAccepted>(parseLine(u"LOGSTAT|100|Welcome|")));
        const auto e = parseLine(u"LOGSTAT|114|Wrong password!|");
        REQUIRE(std::holds_alternative<event::LoginRejected>(e));
        CHECK(std::get<event::LoginRejected>(e).reason == u"Wrong password!");
        CHECK(std::get<event::LoginRejected>(parseLine(u"LOGSTAT|114||")).reason.contains(u"114"));
    }
    SECTION("users")
    {
        const auto e = parseLine(u"UA0|2|xx9zzz|Test Op|KO24ab|0|");
        REQUIRE(std::holds_alternative<event::UserListed>(e));
        const auto &l = std::get<event::UserListed>(e);
        CHECK(l.category == 2);
        CHECK(l.user == User{.call = QStringLiteral("XX9ZZZ"),
                             .name = QStringLiteral("Test Op"),
                             .loc = QStringLiteral("KO24ab"),
                             .state = 0});
        CHECK(std::holds_alternative<event::UserJoined>(parseLine(u"UA5|2|XX9ZZZ|Op|KO24AB|0|")));
        CHECK(std::holds_alternative<event::UserJoined>(parseLine(u"UA2|1|XX9ZZZ|Op|KO24AB|0|")));
        CHECK(std::holds_alternative<event::UserUpdated>(parseLine(u"UM3|2|XX9ZZZ|Op|KO24AB|2|")));
        CHECK(std::get<event::UserLeft>(parseLine(u"UR6|2|XX9ZZZ|")).call == u"XX9ZZZ");
        CHECK(std::holds_alternative<event::UserLeft>(parseLine(u"UR7|2|XX9ZZZ|")));
        CHECK(std::get<event::UserState>(parseLine(u"US4|2|XX9ZZZ|1|")).state == 1);
        CHECK(std::get<event::LocatorChanged>(parseLine(u"LOC|2|XX9ZZZ|JO50AA|")).loc == u"JO50AA");
        CHECK(std::get<event::UserListEnd>(parseLine(u"UE|2|431|")).category == 2);
    }
    SECTION("messages")
    {
        const auto e = parseLine(u"CH|2|1765630800|XX9ZZZ|Op|0|pse sked 144.360 | ok|0|");
        // a '|' in the text cuts it there; the frame is still a message
        REQUIRE(std::holds_alternative<event::Message>(e));
        const ChatLine &l = std::get<event::Message>(e).line;
        CHECK(l.category == 2);
        CHECK(l.time_utc == QDateTime::fromSecsSinceEpoch(1765630800, QTimeZone::UTC));
        CHECK(l.call == u"XX9ZZZ");
        CHECK(l.text == u"pse sked 144.360 ");
        CHECK_FALSE(l.history);

        const auto p = std::get<event::Message>(parseLine(u"CR|2|1765630800|XX9ZZZ|Op|0|hi|XX0AAA|")).line;
        CHECK(p.history);
        CHECK(p.to == u"XX0AAA");
        CHECK_FALSE(p.isPublic());
    }
    SECTION("probes and other lines")
    {
        CHECK(std::holds_alternative<event::Probe>(parseLine(u"CK|")));
        CHECK(std::holds_alternative<event::ProbeAnswer>(parseLine(u"OK")));
        CHECK(std::holds_alternative<event::Other>(parseLine(u"Login:")));
        CHECK(std::holds_alternative<event::Other>(parseLine(u"DL|whatever|")));
        CHECK(std::holds_alternative<event::Other>(
            parseLine(u"UA0|x|XX9ZZZ|Op|KO24AB|0|")));                            // room not a number
        CHECK(std::holds_alternative<event::Other>(parseLine(u"UA0|2|XX9ZZZ|"))); // too short
        CHECK(std::holds_alternative<event::Other>(parseLine(u"CH|2|soon|XX9ZZZ|Op|0|hi|0|")));
        CHECK(std::holds_alternative<event::Other>(parseLine(u"")));
    }
}

TEST_CASE("ON4KST frames are built", "[kst]")
{
    CHECK(loginFrame(u"xx0aaa"_s, u"p%1w"_s, 2, u"JetSked 0.1.0"_s, 1234).value() ==
          "LOGINC|XX0AAA|p%1w|2|JetSked 0.1.0|25|0|1|1234|0|\r\n");
    CHECK(loginFrame(u"XX0AAA"_s, u"pw"_s, 2, u"JetSked"_s, -5).value() ==
          "LOGINC|XX0AAA|pw|2|JetSked|25|0|1|0|0|\r\n");
    CHECK_FALSE(loginFrame(u""_s, u"pw"_s, 2, u"JetSked"_s, 0));
    CHECK_FALSE(loginFrame(u"XX0AAA"_s, u""_s, 2, u"JetSked"_s, 0));
    CHECK_FALSE(loginFrame(u"XX0AAA"_s, u"p|w"_s, 2, u"JetSked"_s, 0));
    CHECK_FALSE(loginFrame(u"XX0AAA"_s, u"pw"_s, 13, u"JetSked"_s, 0));
    const auto bad = loginFrame(u"XX0AAA"_s, u"se|cret"_s, 2, u"JetSked"_s, 0);
    REQUIRE_FALSE(bad);
    CHECK_FALSE(bad.error().message.contains(u"se|cret")); // never echo the password

    CHECK(settingsDoneFrame(2) == "SDONE|2|\r\n");
    CHECK(messageFrame(2, u" pse QRV 144.300 "_s).value() == "MSG|2|0|pse QRV 144.300|0|\r\n");
    CHECK(messageFrame(2, u"%1 percent"_s).value() == "MSG|2|0|%1 percent|0|\r\n");
    CHECK_FALSE(messageFrame(2, u"a|b"_s));
    CHECK_FALSE(messageFrame(2, u"a\nb"_s));
    CHECK_FALSE(messageFrame(2, u"  "_s));
    CHECK(probeAnswerFrame() == "\r\n");
    CHECK(probeFrame() == "CK|\r\n");
    CHECK(categoryName(2) == u"144/432 MHz");
    CHECK(categoryName(0).isEmpty());
    CHECK(categoryName(13).isEmpty());
}

TEST_CASE("ON4KST user list follows the room", "[kst]")
{
    Roster r(2, QStringLiteral("xx0aaa"));
    CHECK(r.apply(parseLine(u"UA0|2|XX9ZZZ|Op|KO24AB|0|")));
    CHECK(r.apply(parseLine(u"UA0|2|XX1BBB|Bee|JO50AA|0|")));
    CHECK_FALSE(r.apply(parseLine(u"UA0|2|XX0AAA|Me|KO24AA|0|"))); // our own call
    CHECK_FALSE(r.apply(parseLine(u"UA0|1|XX2CCC|Other room|JN59AA|0|")));
    CHECK_FALSE(r.apply(parseLine(u"UA0|2|XX9ZZZ|Op|KO24AB|0|"))); // unchanged
    REQUIRE(r.size() == 2);
    CHECK(r.users().front().call == u"XX1BBB"); // sorted by call

    CHECK(r.apply(parseLine(u"LOC|2|XX9ZZZ|KO25CD|")));
    CHECK(r.find(u"xx9zzz"_s)->loc == u"KO25CD");
    CHECK(r.apply(parseLine(u"US4|2|XX9ZZZ|1|")));
    CHECK(r.find(u"XX9ZZZ"_s)->state == 1);
    CHECK(r.apply(parseLine(u"UM3|2|XX9ZZZ|New name|KO25CD|0|")));
    CHECK(r.find(u"XX9ZZZ"_s)->name == u"New name");
    CHECK(r.apply(parseLine(u"UR6|2|XX9ZZZ|")));
    CHECK_FALSE(r.apply(parseLine(u"UR6|2|XX9ZZZ|")));
    CHECK_FALSE(r.apply(parseLine(u"CH|2|1|XX1BBB|Bee|0|hi|0|")));
    CHECK(r.size() == 1);
}

TEST_CASE("ON4KST client logs in, tracks users and chats", "[kst][net]")
{
    FakeKst kst;
    Client client;
    std::vector<Client::State> states;
    QString last_detail;
    std::vector<User> users;
    std::vector<ChatLine> lines;
    QObject::connect(&client, &Client::stateChanged, [&](Client::State s, const QString &d) {
        states.push_back(s);
        last_detail = d;
    });
    QObject::connect(&client, &Client::usersChanged, [&](const std::vector<User> &u) { users = u; });
    QObject::connect(&client, &Client::messageReceived, [&](const ChatLine &l) { lines.push_back(l); });

    client.start(configFor(kst));
    REQUIRE(waitFor([&] { return kst.peer != nullptr; }));
    kst.sendLine(QStringLiteral("Login:"));
    const QString login = QStringLiteral("LOGINC|XX0AAA|se%1cret|2|JetSked test|25|0|1|0|0|");
    REQUIRE(waitFor([&] { return kst.got(login); }));
    CHECK(client.state() == Client::State::LoggingIn);

    kst.sendLine(QStringLiteral("LOGSTAT|100|Welcome|"));
    REQUIRE(waitFor([&] { return kst.got(QStringLiteral("SDONE|2|")); }));
    CHECK(client.state() == Client::State::Online);

    kst.sendLine(QStringLiteral("UA0|2|XX9ZZZ|Op|KO24AB|0|"));
    kst.sendLine(QStringLiteral("UA0|2|XX0AAA|Me|KO24AA|0|"));
    kst.sendLine(QStringLiteral("UE|2|2|"));
    REQUIRE(waitFor([&] { return users.size() == 1; }));
    CHECK(users.front().call == u"XX9ZZZ");

    kst.sendLine(QStringLiteral("CR|2|1765630800|XX9ZZZ|Op|0|old news|0|"));
    kst.sendLine(QStringLiteral("CH|2|1765630860|XX9ZZZ|Op|0|pse sked|XX0AAA|"));
    kst.sendLine(QStringLiteral("CH|1|1765630860|XX3DDD|Elsewhere|0|other room|0|"));
    REQUIRE(waitFor([&] { return lines.size() == 2; }));
    CHECK(lines[0].history);
    CHECK(lines[1].to == u"XX0AAA");

    kst.sendLine(QStringLiteral("CK|"));
    REQUIRE(waitFor([&] { return kst.got(QString()); })); // an empty line answers the probe

    client.send(QStringLiteral("QRV 144.300"));
    REQUIRE(waitFor([&] { return kst.got(QStringLiteral("MSG|2|0|QRV 144.300|0|")); }));

    SECTION("a dropped connection reconnects, asks for the history since, and drops duplicates")
    {
        kst.peer->disconnectFromHost();
        REQUIRE(waitFor([&] {
            return kst.connections == 2 && kst.peer && kst.peer->state() == QAbstractSocket::ConnectedState;
        }));
        CHECK(std::ranges::find(states, Client::State::Reconnecting) != states.end());
        CHECK(users.empty()); // stale users are not shown while offline
        // no prompt this time: the login is sent after login_fallback
        REQUIRE(waitFor([&] {
            return kst.got(QStringLiteral("LOGINC|XX0AAA|se%1cret|2|JetSked test|25|0|1|1765630859|0|"));
        }));
        kst.sendLine(QStringLiteral("LOGSTAT|100|Welcome|"));
        kst.sendLine(QStringLiteral("CR|2|1765630860|XX9ZZZ|Op|0|pse sked|XX0AAA|"));
        kst.sendLine(QStringLiteral("CH|2|1765630900|XX9ZZZ|Op|0|new|0|"));
        REQUIRE(waitFor([&] { return lines.size() == 3; }));
        CHECK(lines.back().text == u"new");
    }
    SECTION("stop() disconnects and stays offline")
    {
        client.stop();
        CHECK(client.state() == Client::State::Offline);
        CHECK(users.empty());
        QCoreApplication::processEvents(QEventLoop::AllEvents, 200);
        CHECK(kst.connections == 1);
        client.send(QStringLiteral("anyone?"));
        CHECK_FALSE(kst.got(QStringLiteral("MSG|2|0|anyone?|0|")));
    }
}

TEST_CASE("ON4KST client does not retry a rejected login", "[kst][net]")
{
    FakeKst kst;
    Client client;
    QString detail;
    QObject::connect(&client, &Client::stateChanged, [&](Client::State, const QString &d) { detail = d; });
    client.start(configFor(kst));
    REQUIRE(waitFor([&] { return !kst.received.empty(); })); // the login, after login_fallback
    kst.sendLine(QStringLiteral("LOGSTAT|114|Wrong password!|"));
    REQUIRE(waitFor([&] { return client.state() == Client::State::Offline; }));
    CHECK(detail == u"Wrong password!");
    QCoreApplication::processEvents(QEventLoop::AllEvents, 300);
    CHECK(kst.connections == 1);
}

TEST_CASE("ON4KST client reconnects when it cannot connect", "[kst][net]")
{
    FakeKst kst;
    const auto config = configFor(kst);
    kst.server.close(); // nothing listens on the port now
    Client client;
    client.start(config);
    REQUIRE(waitFor([&] { return client.state() == Client::State::Reconnecting; }));
    REQUIRE(kst.server.listen(QHostAddress::LocalHost, config.port));
    REQUIRE(waitFor([&] { return kst.connections == 1; }));
    client.stop();
}

TEST_CASE("ON4KST client works from a worker thread", "[kst][net]")
{
    // as in the main window: moved to a thread, driven by queued calls
    FakeKst kst;
    QThread thread;
    auto *client = new Client;
    client->moveToThread(&thread);
    QObject::connect(&thread, &QThread::finished, client, &QObject::deleteLater);
    const QObject context;
    std::vector<User> users;
    Client::State state = Client::State::Offline;
    QObject::connect(client, &Client::usersChanged, &context, [&](const std::vector<User> &u) { users = u; });
    QObject::connect(client, &Client::stateChanged, &context,
                     [&](Client::State s, const QString &) { state = s; });
    thread.start();
    const auto config = configFor(kst);
    QMetaObject::invokeMethod(client, [client, config] { client->start(config); });
    REQUIRE(waitFor([&] { return !kst.received.empty(); })); // the login, after login_fallback
    kst.sendLine(QStringLiteral("LOGSTAT|100|Welcome|"));
    kst.sendLine(QStringLiteral("UA0|2|XX9ZZZ|Op|KO24AB|0|"));
    REQUIRE(waitFor([&] { return users.size() == 1 && state == Client::State::Online; }));
    QMetaObject::invokeMethod(client, &Client::stop);
    REQUIRE(waitFor([&] { return state == Client::State::Offline; }));
    thread.quit();
    thread.wait();
}

TEST_CASE("ON4KST client sends a full room's user list in a few updates", "[kst][net]")
{
    // a room's list arrives as hundreds of UA0 frames; one usersChanged()
    // per frame refilled the GUI's table hundreds of times and froze it
    FakeKst kst;
    Client client;
    int updates = 0;
    std::size_t last = 0;
    QObject::connect(&client, &Client::usersChanged, [&](const std::vector<User> &u) {
        ++updates;
        last = u.size();
    });
    client.start(configFor(kst));
    REQUIRE(waitFor([&] { return !kst.received.empty(); }));
    kst.sendLine(QStringLiteral("LOGSTAT|100|Welcome|"));
    QString frames;
    for (int i = 0; i < 500; ++i)
        frames += QStringLiteral("UA0|2|XX%1ZZ|Op|KO24AB|0|\r\n").arg(i);
    kst.peer->write(frames.toUtf8() + "UE|2|500|\r\n");
    REQUIRE(waitFor([&] { return last == 500; }));
    CHECK(updates <= 3);
    client.stop();
}
