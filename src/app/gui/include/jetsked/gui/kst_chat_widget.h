// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The ON4KST chat tab under the map: connection status with a Connect
// button, the room's users (call, locator, distance and bearing from my
// station) and the messages with an input line. A view only: it shows
// what net::kst::Client reports and asks for actions through signals; the
// main window wires the two together across threads.

#include "jetsked/net/kst/client.h"
#include "jetsked/net/kst/protocol.h"

#include <QSize>
#include <QString>
#include <QWidget>

#include <vector>

QT_BEGIN_NAMESPACE
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
QT_END_NAMESPACE

namespace jetsked::gui {

class KstChatWidget : public QWidget {
    Q_OBJECT
public:
    /// Columns of the user table.
    enum Column : std::uint8_t {
        CallColumn,
        LocColumn,
        DistanceColumn,
        BearingColumn,
        NameColumn,
        ColumnCount
    };

    /// Longest message history kept in the view.
    static constexpr int kMaxLines = 2000;
    /// Rows measured when the user table's columns are fitted to their contents.
    static constexpr int kMeasuredRows = 200;

    explicit KstChatWidget(QWidget *parent = nullptr);

    /// Fixed, the same as the charts' in the other tabs: the status line
    /// wraps, so its hint changed with each status text, and the dock
    /// around the tabs (which follows size hints until the user drags it)
    /// moved the tab bar under the mouse.
    [[nodiscard]] QSize sizeHint() const override { return {640, 220}; }

    /// Our own call (messages to it are highlighted) and locator (distances).
    void setStation(const QString &my_call, const QString &my_loc);
    /// The room's name, shown in the status line.
    void setRoom(const QString &room);

    // For tests.
    [[nodiscard]] QTableWidget *userTable() const noexcept { return m_users; }
    [[nodiscard]] QPlainTextEdit *messageView() const noexcept { return m_messages; }
    [[nodiscard]] QLineEdit *inputEdit() const noexcept { return m_input; }
    [[nodiscard]] QPushButton *connectButton() const noexcept { return m_connect; }
    [[nodiscard]] QLabel *statusLabel() const noexcept { return m_status; }

    void setState(jetsked::net::kst::Client::State state, const QString &detail);
    void setUsers(const std::vector<jetsked::net::kst::User> &users);
    void addMessage(const jetsked::net::kst::ChatLine &line);
    /// A local notice in the message view (a refused message, …).
    void addNotice(const QString &text);

Q_SIGNALS:
    void connectRequested();
    void disconnectRequested();
    void sendRequested(const QString &text);
    /// The user clicked a station with a valid locator.
    void stationChosen(const QString &call, const QString &loc);

private:
    void refreshUsers();
    void submit();
    void chooseRow(int row);

    QLabel *m_status = nullptr;
    QPushButton *m_connect = nullptr;
    QTableWidget *m_users = nullptr;
    QPlainTextEdit *m_messages = nullptr;
    QLineEdit *m_input = nullptr;
    QPushButton *m_send = nullptr;
    std::vector<net::kst::User> m_user_list;
    net::kst::Client::State m_state = net::kst::Client::State::Offline;
    QString m_my_call;
    QString m_my_loc;
    QString m_room;
    QString m_detail; // of the current state, kept when only the room changes
};

} // namespace jetsked::gui
