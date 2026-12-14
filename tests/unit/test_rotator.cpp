// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Rotor tracking: the policy that decides what the rotator is told (no
// sockets), and the rotctld client against a fake rotctld on 127.0.0.1.

#include "jetsked/cat/rotator_policy.h"
#include "jetsked/cat/rotctld_client.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QLocale>
#include <QThread>

#include <algorithm>
#include <chrono>
#include <functional>
#include <limits>
#include <vector>

#include "mock_rotctld.h"

using namespace jetsked::cat;
using namespace std::chrono_literals;
using Catch::Approx;
using jetsked::test::MockRotctld;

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

RotctldClient::Config configFor(const MockRotctld &rot)
{
    RotctldClient::Config c;
    c.host = QStringLiteral("127.0.0.1");
    c.port = rot.port();
    c.reconnect_delays = {50ms};
    return c;
}

/// Sets the default locale for one test and restores it afterwards.
class LocaleGuard {
public:
    explicit LocaleGuard(const QLocale &l) { QLocale::setDefault(l); }
    ~LocaleGuard() { QLocale::setDefault(m_old); }
    LocaleGuard(const LocaleGuard &) = delete;
    LocaleGuard &operator=(const LocaleGuard &) = delete;

private:
    QLocale m_old;
};

using Pos = RotatorPosition;
constexpr RotatorPolicy::Clock::time_point t0{};

} // namespace

TEST_CASE("rotator azimuths are normalised and compared across north", "[cat][rotator]")
{
    CHECK(normalizedAzimuthDeg(0.0) == 0.0);
    CHECK(normalizedAzimuthDeg(360.0) == 0.0);
    CHECK(normalizedAzimuthDeg(-10.0) == Approx(350.0));
    CHECK(normalizedAzimuthDeg(725.5) == Approx(5.5));
    CHECK(normalizedAzimuthDeg(-1e-15) < 360.0);
    CHECK(normalizedAzimuthDeg(std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(azimuthDifferenceDeg(358.0, 2.0) == Approx(4.0));
    CHECK(azimuthDifferenceDeg(10.0, 190.0) == Approx(180.0));
    CHECK(azimuthDifferenceDeg(90.0, 80.0) == Approx(10.0));
}

TEST_CASE("rotator policy points at the DX station when it is chosen", "[cat][rotator]")
{
    RotatorPolicy p;
    // off: nothing is sent, but the DX station is remembered
    CHECK_FALSE(p.setDx(123.4, t0));
    CHECK(p.target() == RotatorPolicy::Target::Dx);
    // switched on: the current target at once, elevation 0
    CHECK(p.setEnabled(true, t0) == Pos{.az_deg = 123.4, .el_deg = 0.0});
    // a new DX station far enough away: at once, whatever the interval
    CHECK(p.setDx(200.0, t0 + 1ms) == Pos{.az_deg = 200.0, .el_deg = 0.0});
    // within the minimum angle (5°): not worth turning
    CHECK_FALSE(p.setDx(204.0, t0 + 2ms));
    CHECK(p.lastSent() == Pos{.az_deg = 200.0, .el_deg = 0.0});
    // across north counts the short way
    CHECK(p.setDx(350.0, t0 + 3ms));
    CHECK_FALSE(p.setDx(-7.0, t0 + 4ms)); // 353°
    CHECK(p.setDx(-20.0, t0 + 5ms) == Pos{.az_deg = 340.0, .el_deg = 0.0});
    // no DX station: the antenna stays where it is
    CHECK_FALSE(p.setDx(std::nullopt, t0 + 6ms));
    CHECK(p.target() == RotatorPolicy::Target::None);
    CHECK_FALSE(p.wanted());
    // switched off and on: the last position is forgotten (the antenna may
    // have been turned by hand), so the same target is sent again
    CHECK(p.setDx(340.0, t0 + 7ms) == std::nullopt); // same as sent
    CHECK_FALSE(p.setEnabled(false, t0 + 8ms));
    CHECK(p.setEnabled(true, t0 + 9ms) == Pos{.az_deg = 340.0, .el_deg = 0.0});
}

TEST_CASE("rotator policy follows a tracked plane at the update interval", "[cat][rotator]")
{
    RotatorPolicy p;
    p.setConfig({.interval = 5s, .min_angle_deg = 5.0, .has_elevation = false});
    REQUIRE(p.setEnabled(true, t0) == std::nullopt); // no target yet
    REQUIRE(p.setDx(90.0, t0));

    // a plane is picked: at once, even right after the DX station; elevation 0 (no elevation axis)
    CHECK(p.setPlane("abc123", 120.0, 12.0, t0 + 1s) == Pos{.az_deg = 120.0, .el_deg = 0.0});
    CHECK(p.target() == RotatorPolicy::Target::Plane);
    // updates within the interval wait, however far the plane moved
    CHECK_FALSE(p.setPlane("abc123", 140.0, 12.0, t0 + 3s));
    CHECK_FALSE(p.setPlane("abc123", 141.0, 12.0, t0 + 5999ms));
    // after the interval the newest position goes
    CHECK(p.setPlane("abc123", 142.0, 12.0, t0 + 6s) == Pos{.az_deg = 142.0, .el_deg = 0.0});
    // after the interval, a change below the minimum angle is still not sent ...
    CHECK_FALSE(p.setPlane("abc123", 145.0, 12.0, t0 + 12s));
    // ... and a big enough one is, without waiting another interval
    CHECK(p.setPlane("abc123", 147.5, 12.0, t0 + 13s) == Pos{.az_deg = 147.5, .el_deg = 0.0});
    // a new DX station meanwhile does not take the antenna from the plane
    CHECK_FALSE(p.setDx(300.0, t0 + 14s));
    // another plane is a new selection: at once
    CHECK(p.setPlane("def456", 10.0, 3.0, t0 + 14500ms) == Pos{.az_deg = 10.0, .el_deg = 0.0});
    // tracking stops (or the plane is lost): back to the DX station at once
    CHECK(p.clearPlane(t0 + 15s) == Pos{.az_deg = 300.0, .el_deg = 0.0});
    CHECK(p.target() == RotatorPolicy::Target::Dx);
    CHECK_FALSE(p.clearPlane(t0 + 16s)); // nothing tracked
}

TEST_CASE("rotator policy sends the plane's elevation only to an elevation rotator", "[cat][rotator]")
{
    RotatorPolicy p;
    p.setConfig({.interval = 1s, .min_angle_deg = 5.0, .has_elevation = true});
    REQUIRE_FALSE(p.setEnabled(true, t0));
    CHECK(p.setPlane("abc123", 45.0, 2.0, t0) == Pos{.az_deg = 45.0, .el_deg = 2.0});
    // an elevation change alone is enough
    CHECK(p.setPlane("abc123", 46.0, 8.0, t0 + 2s) == Pos{.az_deg = 46.0, .el_deg = 8.0});
    // clamped to [0, 90]: a plane below the horizon is sent at 0
    CHECK(p.setPlane("abc123", 46.0, -3.0, t0 + 4s) == Pos{.az_deg = 46.0, .el_deg = 0.0});
    CHECK(p.setPlane("abc123", 46.0, 95.0, t0 + 6s) == Pos{.az_deg = 46.0, .el_deg = 90.0});
    // the DX station is always at elevation 0
    REQUIRE_FALSE(p.setDx(250.0, t0 + 7s));
    CHECK(p.clearPlane(t0 + 7s) == Pos{.az_deg = 250.0, .el_deg = 0.0});
    // invalid values are ignored
    CHECK_FALSE(p.setPlane("abc123", std::numeric_limits<double>::quiet_NaN(), 1.0, t0 + 9s));
    CHECK_FALSE(p.setPlane({}, 10.0, 1.0, t0 + 9s));

    // minimum angle 0: every change goes (after the interval), never a repeat
    RotatorPolicy q;
    q.setConfig({.interval = 0s, .min_angle_deg = 0.0, .has_elevation = false});
    REQUIRE_FALSE(q.setEnabled(true, t0));
    CHECK(q.setDx(100.0, t0));
    CHECK(q.setDx(100.1, t0));
    CHECK_FALSE(q.setDx(100.1, t0));
}

TEST_CASE("rotctld set-position command uses the C locale", "[cat][rotator]")
{
    const LocaleGuard german(QLocale(QLocale::German, QLocale::Germany));
    REQUIRE(QLocale().decimalPoint() == u',');
    CHECK(RotctldClient::setPositionCommand(123.4, 0.0) == "P 123.40 0.00\n");
    CHECK(RotctldClient::setPositionCommand(-90.0, 12.345) == "P 270.00 12.35\n");
    CHECK(RotctldClient::setPositionCommand(359.999, -5.0) == "P 0.00 0.00\n");
    CHECK(RotctldClient::setPositionCommand(720.0, 91.0) == "P 0.00 90.00\n");
}

TEST_CASE("rotctld client sends positions and reconnects", "[cat][rotator][net]")
{
    const LocaleGuard german(QLocale(QLocale::German, QLocale::Germany));
    MockRotctld rot;
    REQUIRE(rot.isListening());
    RotctldClient client;
    std::vector<RotctldClient::State> states;
    std::vector<double> sent;
    QObject::connect(&client, &RotctldClient::stateChanged,
                     [&](RotctldClient::State s, const QString &) { states.push_back(s); });
    QObject::connect(&client, &RotctldClient::positionSent, [&](double az, double) { sent.push_back(az); });

    // a position asked for before the connection is up is sent once it is
    client.start(configFor(rot));
    client.setPosition(123.4, 0.0);
    REQUIRE(waitFor([&] { return sent.size() == 1; }));
    CHECK(rot.positions() == QList<QByteArray>{"P 123.40 0.00"});
    CHECK(client.state() == RotctldClient::State::Connected);
    CHECK(sent.front() == Approx(123.4));

    // only the newest of several waiting positions is sent after the one on its way
    client.setPosition(10.0, 0.0);
    client.setPosition(20.0, 0.0);
    client.setPosition(30.0, 5.5);
    REQUIRE(waitFor([&] { return sent.size() == 3; }));
    CHECK(rot.positions() == QList<QByteArray>{"P 123.40 0.00", "P 10.00 0.00", "P 30.00 5.50"});

    // rotctld restarts: the client reconnects and goes on
    rot.dropConnections();
    REQUIRE(
        waitFor([&] { return rot.connections() == 2 && client.state() == RotctldClient::State::Connected; }));
    CHECK(std::ranges::find(states, RotctldClient::State::Reconnecting) != states.end());
    client.setPosition(45.0, 0.0);
    REQUIRE(waitFor([&] { return sent.size() == 4; }));
    CHECK(rot.positions().back() == "P 45.00 0.00");

    // stop says goodbye and stays off
    client.stop();
    CHECK(client.state() == RotctldClient::State::Off);
    REQUIRE(waitFor([&] { return rot.commands().back() == "q"; }));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 200);
    CHECK(rot.connections() == 2);
    CHECK(states.back() == RotctldClient::State::Off);
}

TEST_CASE("rotctld client reports refused positions and keeps going", "[cat][rotator][net]")
{
    MockRotctld rot;
    rot.setReplyCode(-8); // hamlib RIG_EINVAL
    RotctldClient client;
    std::vector<int> codes;
    QString message;
    int sent = 0;
    QObject::connect(&client, &RotctldClient::commandFailed, [&](int code, const QString &m) {
        codes.push_back(code);
        message = m;
    });
    QObject::connect(&client, &RotctldClient::positionSent, [&](double, double) { ++sent; });
    client.start(configFor(rot));
    client.setPosition(500.0, 0.0);
    REQUIRE(waitFor([&] { return codes.size() == 1; }));
    CHECK(codes.front() == -8);
    CHECK(message.contains(u"P 140.00 0.00"));
    CHECK(client.state() == RotctldClient::State::Connected);
    rot.setReplyCode(0);
    client.setPosition(150.0, 0.0);
    REQUIRE(waitFor([&] { return sent == 1; }));
    CHECK(rot.connections() == 1);
}

TEST_CASE("rotctld client retries when rotctld is not there or does not answer", "[cat][rotator][net]")
{
    MockRotctld rot;
    const quint16 port = rot.port();
    rot.close(); // nothing listens on the port now
    RotctldClient client;
    QString detail;
    QObject::connect(&client, &RotctldClient::stateChanged, [&](RotctldClient::State s, const QString &d) {
        if (s == RotctldClient::State::Reconnecting)
            detail = d;
    });
    auto config = configFor(rot);
    config.port = port;
    config.reply_timeout = 300ms;
    config.reconnect_delays = {200ms};
    client.start(config);
    client.setPosition(77.0, 0.0);
    REQUIRE(waitFor([&] { return client.state() == RotctldClient::State::Reconnecting; }));
    CHECK_FALSE(detail.isEmpty()); // e.g. "Connection refused"

    // rotctld comes up: the waiting position goes out
    REQUIRE(rot.listen(port));
    REQUIRE(waitFor([&] { return !rot.positions().isEmpty(); }));
    CHECK(rot.positions().front() == "P 77.00 0.00");

    // a hung rotctld: no answer within the reply timeout drops the
    // connection, and the unanswered position is sent again after reconnecting
    REQUIRE(waitFor([&] { return client.state() == RotctldClient::State::Connected; }));
    rot.setSilent(true);
    rot.clear();
    client.setPosition(88.0, 0.0);
    REQUIRE(waitFor([&] { return detail.contains(u"answer"); }));
    rot.setSilent(false);
    REQUIRE(waitFor([&] { return rot.positions().size() >= 2; }));
    CHECK(rot.positions().at(0) == "P 88.00 0.00");
    CHECK(rot.positions().at(1) == "P 88.00 0.00");
    client.stop();
}

TEST_CASE("rotctld client works from a worker thread", "[cat][rotator][net]")
{
    // as in the main window: moved to a thread, driven by queued calls
    MockRotctld rot;
    QThread thread;
    auto *client = new RotctldClient;
    client->moveToThread(&thread);
    QObject::connect(&thread, &QThread::finished, client, &QObject::deleteLater);
    RotctldClient::State state = RotctldClient::State::Off;
    int sent = 0;
    const QObject ctx; // receiver in this thread: the signals arrive queued
    QObject::connect(client, &RotctldClient::stateChanged, &ctx,
                     [&](RotctldClient::State s, const QString &) { state = s; });
    QObject::connect(client, &RotctldClient::positionSent, &ctx, [&](double, double) { ++sent; });
    thread.start();
    const auto config = configFor(rot);
    QMetaObject::invokeMethod(client, [client, config] { client->start(config); }, Qt::QueuedConnection);
    QMetaObject::invokeMethod(client, [client] { client->setPosition(210.5, 0.0); }, Qt::QueuedConnection);
    REQUIRE(waitFor([&] { return sent == 1 && state == RotctldClient::State::Connected; }));
    CHECK(rot.positions() == QList<QByteArray>{"P 210.50 0.00"});
    QMetaObject::invokeMethod(client, [client] { client->stop(); }, Qt::QueuedConnection);
    REQUIRE(waitFor([&] { return state == RotctldClient::State::Off; }));
    thread.quit();
    thread.wait();
}
