// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// The ON4KST chat tab: the user table with distances, a click choosing a
// DX station, the input line and the status. Fake calls (docs/privacy.md).

#include "jetsked/gui/elevation_chart.h"
#include "jetsked/gui/kst_chat_widget.h"
#include "jetsked/gui/tab_action.h"

#include <catch2/catch_test_macros.hpp>

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QDockWidget>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimeZone>

#include <chrono>
#include <vector>

using jetsked::gui::ElevationChart;
using jetsked::gui::KstChatWidget;
using jetsked::net::kst::ChatLine;
using jetsked::net::kst::Client;
using jetsked::net::kst::User;

namespace {

int rowOf(const QTableWidget *t, const QString &call)
{
    for (int r = 0; r < t->rowCount(); ++r)
        if (t->item(r, KstChatWidget::CallColumn)->text() == call)
            return r;
    return -1;
}

/// The tabs under the map as the main window builds them: two charts and
/// the chat, in a bottom dock.
struct ChartDock {
    QMainWindow win;
    QTabWidget *tabs = new QTabWidget;
    KstChatWidget *chat = new KstChatWidget;
    QDockWidget *dock = new QDockWidget(QStringLiteral("Path profile"));

    ChartDock()
    {
        win.setCentralWidget(new QWidget);
        tabs->setDocumentMode(true);
        auto *chart = new ElevationChart;
        chart->setMinimumHeight(180);
        tabs->addTab(chart, QStringLiteral("P&ath profile"));
        auto *terrain = new ElevationChart;
        terrain->setView(ElevationChart::View::Terrain);
        tabs->addTab(terrain, QStringLiteral("&Terrain and line of sight"));
        tabs->addTab(chat, QStringLiteral("ON4&KST chat"));
        dock->setWidget(tabs);
        dock->setTitleBarWidget(new QWidget(dock)); // as in MainWindow::buildUi
        dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
        win.addDockWidget(Qt::BottomDockWidgetArea, dock);
        win.resize(1280, 860);
        win.show();
        QCoreApplication::processEvents();
    }

    /// A left click on a tab, as the user makes it.
    void clickTab(int index) const
    {
        QTabBar *bar = tabs->tabBar();
        const QPointF at = bar->tabRect(index).center();
        const QPointF global = bar->mapToGlobal(at);
        QMouseEvent press(QEvent::MouseButtonPress, at, global, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(bar, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, at, global, Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        QApplication::sendEvent(bar, &release);
        QCoreApplication::processEvents();
    }

    /// Where the tab bar is in the window.
    [[nodiscard]] QRect tabBarGeometry() const
    {
        QCoreApplication::processEvents();
        return {tabs->tabBar()->mapTo(&win, QPoint(0, 0)), tabs->tabBar()->size()};
    }
};

} // namespace

TEST_CASE("chat tab lists users by distance and picks a DX station", "[gui][chat]")
{
    KstChatWidget w;
    w.setStation(QStringLiteral("xx0aaa"), QStringLiteral("KO24AA"));
    w.setUsers({User{.call = QStringLiteral("XX1FAR"),
                     .name = QStringLiteral("Far"),
                     .loc = QStringLiteral("JN59AA")},
                User{.call = QStringLiteral("XX2NEAR"),
                     .name = QStringLiteral("Near"),
                     .loc = QStringLiteral("KO25AA")},
                User{.call = QStringLiteral("XX3NOLOC"),
                     .name = QStringLiteral("None"),
                     .loc = QStringLiteral("?")}});
    const QTableWidget *t = w.userTable();
    REQUIRE(t->rowCount() == 3);
    CHECK(t->item(0, KstChatWidget::CallColumn)->text() == u"XX2NEAR"); // nearest first
    const int far = rowOf(t, QStringLiteral("XX1FAR"));
    REQUIRE(far >= 0);
    CHECK(t->item(far, KstChatWidget::DistanceColumn)->data(Qt::DisplayRole).toDouble() > 900.0);
    CHECK(t->item(rowOf(t, QStringLiteral("XX3NOLOC")), KstChatWidget::DistanceColumn)->text().isEmpty());
    CHECK(rowOf(t, QStringLiteral("XX3NOLOC")) == 2); // no locator: last

    std::vector<std::pair<QString, QString>> chosen;
    QObject::connect(&w, &KstChatWidget::stationChosen,
                     [&](const QString &call, const QString &loc) { chosen.emplace_back(call, loc); });
    Q_EMIT w.userTable()->cellClicked(far, KstChatWidget::NameColumn);
    REQUIRE(chosen.size() == 1);
    CHECK(chosen.front() == std::pair{QStringLiteral("XX1FAR"), QStringLiteral("JN59AA")});
    Q_EMIT w.userTable()->cellClicked(rowOf(t, QStringLiteral("XX3NOLOC")), 0);
    CHECK(chosen.size() == 1); // no locator: nothing to show

    // my locator moves: the distances follow
    w.setStation(QStringLiteral("XX0AAA"), QStringLiteral("JN59AA"));
    CHECK(t->item(0, KstChatWidget::CallColumn)->text() == u"XX1FAR");
}

TEST_CASE("chat tab sends only while online", "[gui][chat]")
{
    KstChatWidget w;
    std::vector<QString> sent;
    int connects = 0;
    int disconnects = 0;
    QObject::connect(&w, &KstChatWidget::sendRequested, [&](const QString &t) { sent.push_back(t); });
    QObject::connect(&w, &KstChatWidget::connectRequested, [&] { ++connects; });
    QObject::connect(&w, &KstChatWidget::disconnectRequested, [&] { ++disconnects; });

    CHECK_FALSE(w.inputEdit()->isEnabled());
    w.connectButton()->click();
    CHECK(connects == 1);

    w.setRoom(QStringLiteral("144/432 MHz"));
    w.setState(Client::State::Online, {});
    CHECK(w.statusLabel()->text().contains(u"144/432 MHz"));
    REQUIRE(w.inputEdit()->isEnabled());
    w.inputEdit()->setText(QStringLiteral("  QRV 144.300  "));
    Q_EMIT w.inputEdit()->returnPressed();
    CHECK(sent == std::vector{QStringLiteral("QRV 144.300")});
    CHECK(w.inputEdit()->text().isEmpty());
    w.connectButton()->click();
    CHECK(disconnects == 1);

    w.setState(Client::State::Offline, QStringLiteral("Wrong password!"));
    CHECK(w.statusLabel()->text().contains(u"Wrong password!"));
    CHECK_FALSE(w.inputEdit()->isEnabled());
}

TEST_CASE("chat tab shows messages and highlights mine", "[gui][chat]")
{
    KstChatWidget w;
    w.setStation(QStringLiteral("XX0AAA"), QStringLiteral("KO24AA"));
    const auto t = QDateTime::fromSecsSinceEpoch(1765630860, QTimeZone::UTC);
    w.addMessage(ChatLine{.category = 2,
                          .time_utc = t,
                          .call = QStringLiteral("XX9ZZZ"),
                          .name = {},
                          .text = QStringLiteral("<b>cq</b> 144.300"),
                          .to = {}});
    w.addMessage(ChatLine{.category = 2,
                          .time_utc = t,
                          .call = QStringLiteral("XX9ZZZ"),
                          .name = {},
                          .text = QStringLiteral("pse sked"),
                          .to = QStringLiteral("XX0AAA")});
    const QString text = w.messageView()->toPlainText();
    CHECK(text.contains(u"13:01 XX9ZZZ: <b>cq</b> 144.300")); // escaped, not markup
    CHECK(text.contains(u"XX9ZZZ → XX0AAA: pse sked"));

    if (const QByteArray shot = qgetenv("JETSKED_SHOT"); !shot.isEmpty()) {
        w.setRoom(QStringLiteral("144/432 MHz"));
        w.setState(Client::State::Online, {});
        w.setUsers({User{.call = QStringLiteral("XX1FAR"),
                         .name = QStringLiteral("Far"),
                         .loc = QStringLiteral("JN59AA")},
                    User{.call = QStringLiteral("XX2NEAR"),
                         .name = QStringLiteral("Near"),
                         .loc = QStringLiteral("KO25AA")}});
        w.resize(900, 260);
        w.show();
        w.grab().save(QString::fromLocal8Bit(shot));
    }
}

TEST_CASE("chat tab keeps its size hint and the dock still while it updates", "[gui][chat]")
{
    // the status line wraps: its size hint followed each status text, and the
    // dock under the map (which follows size hints until the user drags it)
    // grew and shrank with it, moving the tab bar away under the mouse
    ChartDock d;
    const QSize hint = d.chat->sizeHint();
    const QRect bar = d.tabBarGeometry();
    const QRect dock = d.dock->geometry();
    const auto unchanged = [&] {
        CHECK(d.chat->sizeHint() == hint);
        CHECK(d.tabBarGeometry() == bar);
        CHECK(d.dock->geometry() == dock);
    };

    d.clickTab(2);
    CHECK(d.tabs->currentIndex() == 2);
    unchanged();
    d.chat->setRoom(QStringLiteral("144/432 MHz"));
    d.chat->setState(Client::State::Online, {});
    unchanged();
    d.chat->setState(Client::State::Offline,
                     QStringLiteral("The server closed the connection before the login "
                                    "finished; it may be busy, so try again later."));
    unchanged();
    std::vector<User> users;
    users.reserve(200);
    for (int i = 0; i < 200; ++i)
        users.push_back(User{.call = QStringLiteral("XX%1ABC").arg(i),
                             .name = QStringLiteral("A rather long name %1").arg(i),
                             .loc = QStringLiteral("JN59AA")});
    d.chat->setUsers(users);
    unchanged();
    d.clickTab(0);
    CHECK(d.tabs->currentIndex() == 0);
    unchanged();
}

TEST_CASE("a click on the chat tab is not undone by the terrain menu item", "[gui][chat]")
{
    // View > Profile: terrain and line of sight follows the terrain tab; when
    // a click left the terrain tab for the chat, unchecking it sent the tabs
    // back to the path tab, so the chat tab only opened from the path tab
    const ChartDock d;
    QAction terrain(QStringLiteral("Profile: &terrain and line of sight"));
    jetsked::gui::linkTabToAction(d.tabs, 1, &terrain);
    CHECK_FALSE(terrain.isChecked());

    d.clickTab(1);
    CHECK(d.tabs->currentIndex() == 1);
    CHECK(terrain.isChecked());
    d.clickTab(2);
    CHECK(d.tabs->currentIndex() == 2);
    CHECK_FALSE(terrain.isChecked());
    d.clickTab(1);
    d.clickTab(2);
    CHECK(d.tabs->currentIndex() == 2);

    // the menu item itself still switches both ways
    terrain.trigger();
    CHECK(d.tabs->currentIndex() == 1);
    CHECK(terrain.isChecked());
    terrain.trigger();
    CHECK(d.tabs->currentIndex() == 0);
    CHECK_FALSE(terrain.isChecked());
}

TEST_CASE("chat tab keeps the state's detail when the settings are saved", "[gui][chat]")
{
    // the main window sets the room on every settings save (a tool bar edit)
    KstChatWidget w;
    w.setRoom(QStringLiteral("144/432 MHz"));
    w.setState(Client::State::Offline, QStringLiteral("Wrong password!"));
    w.setRoom(QStringLiteral("144/432 MHz"));
    CHECK(w.statusLabel()->text().contains(u"Wrong password!"));
    w.setState(Client::State::Online, {});
    w.setRoom(QStringLiteral("50/70 MHz"));
    CHECK(w.statusLabel()->text().contains(u"50/70 MHz"));
}

TEST_CASE("chat tab fills a full room quickly", "[gui][chat]")
{
    // the user table fitted its columns on every setItem(): quadratic, and a
    // room of a few hundred users froze the window (perf: 98 % in
    // QHeaderView::resizeSections under refreshUsers)
    KstChatWidget w;
    w.setStation(QStringLiteral("XX0AAA"), QStringLiteral("KO24AA"));
    w.resize(900, 300);
    w.show();
    // laid out and painted, as in the app: only then does the header resize
    // its sections on each change
    w.setUsers(
        {User{.call = QStringLiteral("XX0BBB"), .name = {}, .loc = QStringLiteral("KO24AB"), .state = 0}});
    for (int i = 0; i < 5; ++i)
        QApplication::processEvents();
    std::vector<User> users;
    users.reserve(1000);
    for (int i = 0; i < 1000; ++i)
        users.push_back(User{.call = QStringLiteral("XX%1ZZ").arg(i),
                             .name = QStringLiteral("Operator %1").arg(i),
                             .loc = QStringLiteral("KO24AB"),
                             .state = 0});
    const auto start = std::chrono::steady_clock::now();
    for (int round = 0; round < 3; ++round)
        w.setUsers(users);
    const auto took = std::chrono::steady_clock::now() - start;
    CHECK(w.userTable()->rowCount() == 1000);
    CHECK(took < std::chrono::seconds{5});
    // the offscreen platform does not reproduce the per-item resize the app
    // showed, so check its cause: no section may fit itself to its contents
    for (int c = 0; c < KstChatWidget::ColumnCount; ++c)
        CHECK(w.userTable()->horizontalHeader()->sectionResizeMode(c) != QHeaderView::ResizeToContents);
    CHECK(w.userTable()->columnWidth(KstChatWidget::CallColumn) >=
          w.userTable()->fontMetrics().horizontalAdvance(QStringLiteral("XX999ZZ")));
}
