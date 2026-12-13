// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/kst_chat_widget.h"

#include "jetsked/core/geo.h"
#include "jetsked/core/maidenhead.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>

namespace jetsked::gui {

using namespace Qt::StringLiterals;

namespace {

using State = net::kst::Client::State;

std::optional<geo::GeoPoint> pointOf(const QString &loc)
{
    return maidenhead::isValid(loc.toStdString()) ? maidenhead::toLatLon(loc.toStdString()) : std::nullopt;
}

/// A table item that sorts by its number, not its text; an empty one (no
/// usable locator) sorts after every number.
class NumberItem final : public QTableWidgetItem {
public:
    explicit NumberItem(std::optional<double> value)
    {
        if (value)
            setData(Qt::DisplayRole, std::round(*value));
        setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    bool operator<(const QTableWidgetItem &other) const override
    {
        const QVariant a = data(Qt::DisplayRole);
        const QVariant b = other.data(Qt::DisplayRole);
        if (!a.isValid() || !b.isValid())
            return a.isValid() && !b.isValid();
        return a.toDouble() < b.toDouble();
    }
};

} // namespace

KstChatWidget::KstChatWidget(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    auto *top = new QHBoxLayout;
    m_status = new QLabel(this);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    m_connect = new QPushButton(this);
    connect(m_connect, &QPushButton::clicked, this, [this] {
        if (m_state == State::Offline)
            Q_EMIT connectRequested();
        else
            Q_EMIT disconnectRequested();
    });
    top->addWidget(m_status, 1);
    top->addWidget(m_connect);
    layout->addLayout(top);

    auto *split = new QSplitter(Qt::Horizontal, this);
    m_users = new QTableWidget(0, ColumnCount, split);
    m_users->setHorizontalHeaderLabels({tr("Call"), tr("Locator"), tr("km"), tr("Bearing"), tr("Name")});
    m_users->verticalHeader()->hide();
    // not ResizeToContents: that re-measures every row on every setItem(),
    // which made a refill quadratic and froze the window on a full room;
    // refreshUsers() measures the columns once per refill instead
    m_users->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_users->horizontalHeader()->setResizeContentsPrecision(kMeasuredRows);
    m_users->horizontalHeader()->setStretchLastSection(true);
    m_users->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_users->setSelectionMode(QAbstractItemView::SingleSelection);
    m_users->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_users->setSortingEnabled(true);
    m_users->sortByColumn(DistanceColumn, Qt::AscendingOrder);
    m_users->setToolTip(tr("Click a station to show the path to it"));
    connect(m_users, &QTableWidget::cellClicked, this, [this](int row, int) { chooseRow(row); });
    connect(m_users, &QTableWidget::itemActivated, this,
            [this](const QTableWidgetItem *item) { chooseRow(item->row()); });

    auto *chat = new QWidget(split);
    auto *chat_layout = new QVBoxLayout(chat);
    chat_layout->setContentsMargins(0, 0, 0, 0);
    m_messages = new QPlainTextEdit(chat);
    m_messages->setReadOnly(true);
    m_messages->setMaximumBlockCount(kMaxLines);
    m_messages->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_messages->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    chat_layout->addWidget(m_messages, 1);
    auto *input_row = new QHBoxLayout;
    m_input = new QLineEdit(chat);
    m_input->setPlaceholderText(tr("Message to the room; /cq CALL text for one station"));
    m_input->setMaxLength(400);
    m_send = new QPushButton(tr("Send"), chat);
    connect(m_input, &QLineEdit::returnPressed, this, &KstChatWidget::submit);
    connect(m_send, &QPushButton::clicked, this, &KstChatWidget::submit);
    input_row->addWidget(m_input, 1);
    input_row->addWidget(m_send);
    chat_layout->addLayout(input_row);

    split->addWidget(m_users);
    split->addWidget(chat);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    layout->addWidget(split, 1);

    setState(State::Offline, {});
}

void KstChatWidget::setStation(const QString &my_call, const QString &my_loc)
{
    m_my_call = my_call.trimmed().toUpper();
    if (my_loc == m_my_loc)
        return;
    m_my_loc = my_loc;
    refreshUsers();
}

void KstChatWidget::setRoom(const QString &room)
{
    // called on every settings save: keep the state's detail (an error)
    if (room == m_room)
        return;
    m_room = room;
    setState(m_state, m_detail);
}

void KstChatWidget::setState(State state, const QString &detail)
{
    m_state = state;
    m_detail = detail;
    QString text;
    switch (state) {
    case State::Offline: text = tr("Not connected to the ON4KST chat."); break;
    case State::Connecting: text = tr("Connecting to ON4KST…"); break;
    case State::LoggingIn: text = tr("Logging in to ON4KST…"); break;
    case State::Online:
        text = m_room.isEmpty() ? tr("Connected to ON4KST.") : tr("Connected to ON4KST, %1.").arg(m_room);
        break;
    case State::Reconnecting: text = tr("Connection lost; trying again…"); break;
    }
    if (!detail.isEmpty())
        text += u' ' + detail;
    m_status->setText(text);
    m_connect->setText(state == State::Offline ? tr("&Connect") : tr("Dis&connect"));
    const bool online = state == State::Online;
    m_input->setEnabled(online);
    m_send->setEnabled(online);
}

void KstChatWidget::setUsers(const std::vector<net::kst::User> &users)
{
    m_user_list = users;
    refreshUsers();
}

void KstChatWidget::refreshUsers()
{
    const auto me = pointOf(m_my_loc);
    // keep the selected station selected across updates
    QString selected;
    if (const auto *item = m_users->currentItem(); item && m_users->item(item->row(), CallColumn))
        selected = m_users->item(item->row(), CallColumn)->text();

    m_users->setUpdatesEnabled(false);
    m_users->setSortingEnabled(false);
    m_users->clearContents();
    m_users->setRowCount(static_cast<int>(m_user_list.size()));
    for (std::size_t i = 0; i < m_user_list.size(); ++i) {
        const auto &u = m_user_list[i];
        const auto row = static_cast<int>(i);
        const auto there = pointOf(u.loc);
        std::optional<double> dist;
        std::optional<double> bearing;
        if (me && there) {
            dist = geo::distanceKm(*me, *there);
            bearing = geo::bearingDeg(*me, *there);
        }
        m_users->setItem(row, CallColumn, new QTableWidgetItem(u.call));
        m_users->setItem(row, LocColumn, new QTableWidgetItem(u.loc));
        m_users->setItem(row, DistanceColumn, new NumberItem(dist));
        m_users->setItem(row, BearingColumn, new NumberItem(bearing));
        m_users->setItem(row, NameColumn, new QTableWidgetItem(u.name));
        if (!there) {
            for (int c = 0; c < ColumnCount; ++c)
                m_users->item(row, c)->setForeground(palette().brush(QPalette::Disabled, QPalette::Text));
        }
    }
    m_users->setSortingEnabled(true);
    for (int c = 0; c < NameColumn; ++c) // the name column stretches
        m_users->resizeColumnToContents(c);
    m_users->setUpdatesEnabled(true);
    if (!selected.isEmpty()) {
        const auto found = m_users->findItems(selected, Qt::MatchExactly);
        for (const QTableWidgetItem *item : found) {
            if (item->column() == CallColumn) {
                const QSignalBlocker block(m_users);
                m_users->setCurrentCell(item->row(), CallColumn);
                break;
            }
        }
    }
}

void KstChatWidget::chooseRow(int row)
{
    const QTableWidgetItem *call = m_users->item(row, CallColumn);
    const QTableWidgetItem *loc = m_users->item(row, LocColumn);
    if (!call || !loc || !pointOf(loc->text()))
        return; // no usable locator: nothing to show a path to
    Q_EMIT stationChosen(call->text(), loc->text());
}

void KstChatWidget::addMessage(const net::kst::ChatLine &line)
{
    const QString time = line.time_utc.toUTC().toString(QStringLiteral("HH:mm"));
    QString who = line.call;
    if (!line.to.isEmpty())
        who += QStringLiteral(" → ") + line.to;
    const QString text = time + u' ' + who + QStringLiteral(": ") + line.text;
    const bool to_me = !m_my_call.isEmpty() && line.to == m_my_call;
    const bool mentions_me = !m_my_call.isEmpty() && line.text.contains(m_my_call, Qt::CaseInsensitive);
    QString html = text.toHtmlEscaped();
    if (to_me || mentions_me)
        html = u"<b>"_s + html + u"</b>"_s;
    else if (line.history)
        html = u"<span style=\"color: "_s + palette().color(QPalette::PlaceholderText).name() + u"\">"_s +
               html + u"</span>"_s;
    m_messages->appendHtml(html);
}

void KstChatWidget::addNotice(const QString &text)
{
    m_messages->appendHtml(u"<i>"_s + text.toHtmlEscaped() + u"</i>"_s);
}

void KstChatWidget::submit()
{
    const QString text = m_input->text().trimmed();
    if (text.isEmpty() || m_state != State::Online)
        return;
    Q_EMIT sendRequested(text);
    m_input->clear();
}

} // namespace jetsked::gui
