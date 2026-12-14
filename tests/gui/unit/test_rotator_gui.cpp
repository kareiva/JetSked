// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// Rotor tracking in the GUI: the Options Hamlib tab, and the switch (check
// box and menu action) driving a fake rotctld on 127.0.0.1.

#include "jetsked/gui/options_dialog.h"
#include "jetsked/gui/rotator_controller.h"
#include "jetsked/gui/secret_store.h"

#include <catch2/catch_test_macros.hpp>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QSet>
#include <QSpinBox>
#include <QTabWidget>

#include <chrono>
#include <functional>

#include "mock_rotctld.h"

using namespace jetsked;
using namespace jetsked::gui;
using namespace std::chrono_literals;
using jetsked::test::MockRotctld;

namespace {

bool waitFor(const std::function<bool()> &done, std::chrono::milliseconds timeout = 5s)
{
    const auto end = std::chrono::steady_clock::now() + timeout;
    while (!done()) {
        if (std::chrono::steady_clock::now() > end)
            return false;
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

/// The mnemonic letter of \p text ("Ham&lib" → 'L'), or 0.
QChar mnemonic(const QString &text)
{
    for (qsizetype i = 0; i + 1 < text.size(); ++i) {
        if (text[i] != u'&')
            continue;
        if (text[i + 1] == u'&') {
            ++i;
            continue;
        }
        return text[i + 1].toUpper();
    }
    return {};
}

} // namespace

TEST_CASE("options Hamlib tab edits rotctld and rigctld", "[gui][dialogs][rotator]")
{
    const Settings s;
    MemorySecretStore secrets;
    OptionsDialog d(s, secrets);

    // its own tab with a mnemonic no other tab has
    d.showHamlibPage();
    CHECK(d.tabs()->tabText(d.tabs()->currentIndex()) == u"Ham&lib");
    QSet<QChar> letters;
    for (int i = 0; i < d.tabs()->count(); ++i) {
        const QChar m = mnemonic(d.tabs()->tabText(i));
        INFO(d.tabs()->tabText(i).toStdString());
        CHECK(!m.isNull());
        CHECK_FALSE(letters.contains(m));
        letters.insert(m);
    }

    // defaults: the local daemons on their default ports
    CHECK(d.rotatorHostEdit()->text() == u"127.0.0.1");
    CHECK(d.rotatorPortBox()->value() == 4533);
    CHECK(d.rotatorIntervalBox()->value() == 5);
    CHECK(d.rotatorMinAngleBox()->value() == 5.0);
    CHECK_FALSE(d.rotatorElevationBox()->isChecked());
    CHECK(d.rigHostEdit()->text() == u"127.0.0.1");
    CHECK(d.rigPortBox()->value() == 4532);
    CHECK(d.settings() == s);

    d.rotatorHostEdit()->setText(QStringLiteral("shack-pi.local"));
    d.rotatorPortBox()->setValue(4600);
    d.rotatorIntervalBox()->setValue(2);
    d.rotatorMinAngleBox()->setValue(2.5);
    d.rotatorElevationBox()->setChecked(true);
    d.rigHostEdit()->setText(QStringLiteral("::1"));
    d.rigPortBox()->setValue(4700);
    REQUIRE(d.isInputValid());
    Settings e = d.settings();
    CHECK(e.rotator_host == u"shack-pi.local");
    CHECK(e.rotator_port == 4600);
    CHECK(e.rotator_interval_s == 2);
    CHECK(e.rotator_min_angle_deg == 2.5);
    CHECK(e.rotator_elevation);
    CHECK(e.rig_host == u"::1");
    CHECK(e.rig_port == 4700);

    // an empty address means this computer and does not block OK
    d.rotatorHostEdit()->clear();
    CHECK(d.isInputValid());
    CHECK(d.settings().rotator_host == u"127.0.0.1");

    // a malformed address blocks OK, with the reason (UX.md rule 2)
    d.rotatorHostEdit()->setText(QStringLiteral("http://shack"));
    CHECK_FALSE(d.isInputValid());
    CHECK(d.inputError()->contains(u"rotctld"));
    d.rotatorHostEdit()->setText(QStringLiteral("192.168.1.20"));
    d.rigHostEdit()->setText(QStringLiteral("bad host"));
    CHECK(d.inputError()->contains(u"rigctld"));
    d.rigHostEdit()->setText(QStringLiteral("rig-1.example.org"));
    CHECK(d.isInputValid());

    CHECK(settings_check::isHost(QStringLiteral("localhost")));
    CHECK(settings_check::isHost(QStringLiteral("10.0.0.1")));
    CHECK(settings_check::isHost(QStringLiteral("fe80::1")));
    CHECK_FALSE(settings_check::isHost(QStringLiteral("-bad.example")));
    CHECK_FALSE(settings_check::isHost(QStringLiteral("a_b")));
    CHECK_FALSE(settings_check::isHost(QString()));
}

TEST_CASE("rotor tracking switch drives rotctld", "[gui][rotator]")
{
    MockRotctld rot;
    REQUIRE(rot.isListening());
    Settings s;
    s.rotator_port = rot.port();
    s.rotator_interval_s = 5;
    s.rotator_min_angle_deg = 5.0;

    QCheckBox box;
    QAction action(nullptr);
    RotatorController c;
    auto now = RotatorController::Clock::time_point{} + 1h;
    c.setClock([&] { return now; });
    c.applySettings(s);
    c.bind(&box, &action);
    QStringList messages;
    QObject::connect(&c, &RotatorController::message, [&](const QString &m) { messages.push_back(m); });

    // off at start: the DX station is remembered, nothing is connected
    CHECK_FALSE(box.isChecked());
    CHECK(action.isCheckable());
    CHECK_FALSE(action.isChecked());
    c.setDxBearing(123.4);
    QApplication::processEvents(QEventLoop::AllEvents, 100);
    CHECK(rot.connections() == 0);

    // the box switches it on: connected, pointed at the DX station; the
    // menu action shows the same state (UX.md rule 3)
    box.setChecked(true);
    CHECK(c.isEnabled());
    CHECK(action.isChecked());
    REQUIRE(waitFor([&] { return rot.positions().size() == 1; }));
    CHECK(rot.positions().front() == "P 123.40 0.00");
    REQUIRE(waitFor([&] { return c.clientState() == cat::RotctldClient::State::Connected; }));
    REQUIRE(waitFor([&] { return box.toolTip().contains(u"az 123.4"); }));
    CHECK(messages.size() == 1); // "connected", once

    // a tracked plane: at once, then at most every 5 s
    c.setPlane("4b1814", 140.0, 4.0);
    REQUIRE(waitFor([&] { return rot.positions().size() == 2; }));
    CHECK(rot.positions().back() == "P 140.00 0.00"); // no elevation axis
    now += 2s;
    c.setPlane("4b1814", 150.0, 4.0);
    QApplication::processEvents(QEventLoop::AllEvents, 100);
    CHECK(rot.positions().size() == 2);
    now += 4s;
    c.setPlane("4b1814", 151.0, 4.0);
    REQUIRE(waitFor([&] { return rot.positions().size() == 3; }));
    CHECK(rot.positions().back() == "P 151.00 0.00");

    // plane tracking stops: back to the DX station
    c.clearPlane();
    REQUIRE(waitFor([&] { return rot.positions().size() == 4; }));
    CHECK(rot.positions().back() == "P 123.40 0.00");

    // the menu action switches it off, and the box follows; the connection closes
    action.setChecked(false);
    CHECK_FALSE(c.isEnabled());
    CHECK_FALSE(box.isChecked());
    REQUIRE(waitFor([&] { return rot.openConnections() == 0; }));
    c.setDxBearing(200.0);
    QApplication::processEvents(QEventLoop::AllEvents, 100);
    CHECK(rot.positions().size() == 4);

    // rotctld not reachable: one message, a red switch, and retries in the background
    rot.close();
    action.setChecked(true);
    REQUIRE(waitFor([&] { return c.clientState() == cat::RotctldClient::State::Reconnecting; }));
    CHECK(box.toolTip().contains(u"No connection"));
    CHECK(box.palette().color(QPalette::WindowText) == QColor(Qt::darkRed));
    const auto before = messages.size();
    QApplication::processEvents(QEventLoop::AllEvents, 1500); // a reconnect attempt or two
    CHECK(messages.size() == before);
    box.setChecked(false);
    CHECK(box.palette().color(QPalette::WindowText) != QColor(Qt::darkRed));
}
