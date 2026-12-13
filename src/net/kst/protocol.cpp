// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/net/kst/protocol.h"

#include <QList>
#include <QTimeZone>

#include <algorithm>
#include <array>

namespace jetsked::net::kst {

using namespace Qt::StringLiterals;

namespace {

constexpr std::array<QLatin1StringView, kMaxCategory> kCategoryNames{
    QLatin1StringView{"50/70 MHz"},
    QLatin1StringView{"144/432 MHz"},
    QLatin1StringView{"Microwave"},
    QLatin1StringView{"EME/JT65"},
    QLatin1StringView{"Low Band"},
    QLatin1StringView{"50 MHz IARU Region 3"},
    QLatin1StringView{"50 MHz IARU Region 2"},
    QLatin1StringView{"144/432 MHz IARU Region 2"},
    QLatin1StringView{"144/432 MHz IARU Region 3"},
    QLatin1StringView{"kHz (2000-630 m)"},
    QLatin1StringView{"WARC (30, 17, 12 m)"},
    QLatin1StringView{"28 MHz"},
};

constexpr QLatin1StringView kCrLf{"\r\n"};

bool breaksFrame(const QString &v)
{
    return v.contains(u'|') || v.contains(u'\r') || v.contains(u'\n');
}

std::optional<int> number(QStringView v)
{
    bool ok = false;
    const int n = v.trimmed().toInt(&ok);
    return ok ? std::optional<int>(n) : std::nullopt;
}

/// The fields of "a|b|c|": {"a", "b", "c", ""}.
QList<QStringView> fields(QStringView line)
{
    return line.split(u'|');
}

/// A user from fields call, name, loc, state at \p at; nullopt if short or
/// the state is not a number.
std::optional<User> userAt(const QList<QStringView> &f, qsizetype at)
{
    if (f.size() < at + 4)
        return std::nullopt;
    const auto state = number(f[at + 3]);
    if (!state || f[at].trimmed().isEmpty())
        return std::nullopt;
    return User{.call = f[at].trimmed().toString().toUpper(),
                .name = f[at + 1].trimmed().toString(),
                .loc = f[at + 2].trimmed().toString(),
                .state = *state};
}

} // namespace

QString categoryName(int category)
{
    if (category < kMinCategory || category > kMaxCategory)
        return {};
    return {kCategoryNames.at(static_cast<std::size_t>(category - 1))};
}

Event parseLine(QStringView line)
{
    const auto other = [line] { return event::Other{.text = line.toString()}; };
    const auto f = fields(line);
    const QStringView op = f.front().trimmed();

    if (op == u"CK")
        return event::Probe{};
    if (op == u"OK")
        return event::ProbeAnswer{};
    if (op == u"LOGSTAT") {
        if (f.size() < 2)
            return other();
        if (f[1].trimmed() == u"100")
            return event::LoginAccepted{};
        return event::LoginRejected{.reason =
                                        f.size() > 2 && !f[2].trimmed().isEmpty()
                                            ? f[2].trimmed().toString()
                                            : QStringLiteral("login rejected (%1)").arg(f[1].trimmed())};
    }
    if (op == u"LOC") {
        if (f.size() < 4 || f[2].trimmed().isEmpty())
            return other();
        return event::LocatorChanged{.call = f[2].trimmed().toString().toUpper(),
                                     .loc = f[3].trimmed().toString()};
    }

    // every other frame we use has the room as its second field
    if (f.size() < 2)
        return other();
    const auto category = number(f[1]);
    if (!category)
        return other();

    if (op == u"UA0" || op == u"UA5" || op == u"UA2" || op == u"UM3") {
        const auto user = userAt(f, 2);
        if (!user)
            return other();
        if (op == u"UA0")
            return event::UserListed{.category = *category, .user = *user};
        if (op == u"UM3")
            return event::UserUpdated{.category = *category, .user = *user};
        return event::UserJoined{.category = *category, .user = *user};
    }
    if (op == u"UR6" || op == u"UR7") {
        if (f.size() < 3 || f[2].trimmed().isEmpty())
            return other();
        return event::UserLeft{.category = *category, .call = f[2].trimmed().toString().toUpper()};
    }
    if (op == u"US4") {
        const auto state = f.size() >= 4 ? number(f[3]) : std::nullopt;
        if (!state || f[2].trimmed().isEmpty())
            return other();
        return event::UserState{
            .category = *category, .call = f[2].trimmed().toString().toUpper(), .state = *state};
    }
    if (op == u"UE")
        return event::UserListEnd{.category = *category};
    if (op == u"CH" || op == u"CR") {
        // CH|room|epoch|call|name|0|text|to|
        if (f.size() < 8)
            return other();
        bool ok = false;
        const qint64 epoch = f[2].trimmed().toLongLong(&ok);
        if (!ok || f[3].trimmed().isEmpty())
            return other();
        const QStringView to = f[7].trimmed();
        return event::Message{.line =
                                  ChatLine{.category = *category,
                                           .time_utc = QDateTime::fromSecsSinceEpoch(epoch, QTimeZone::UTC),
                                           .call = f[3].trimmed().toString().toUpper(),
                                           .name = f[4].trimmed().toString(),
                                           .text = f[6].toString(),
                                           .to = to == u"0" ? QString() : to.toString().toUpper(),
                                           .history = op == u"CR"}};
    }
    return other();
}

Result<QByteArray> loginFrame(const QString &call, const QString &password, int category,
                              const QString &client_name, qint64 history_from_utc)
{
    const QString c = call.trimmed().toUpper();
    if (c.isEmpty() || breaksFrame(c))
        return fail(QStringLiteral("the ON4KST call is empty or contains '|'"));
    if (password.isEmpty() || breaksFrame(password))
        return fail(QStringLiteral("the ON4KST password is empty or contains '|' or a line break"));
    if (category < kMinCategory || category > kMaxCategory)
        return fail(QStringLiteral("unknown ON4KST chat room %1").arg(category));
    const QString client = client_name.trimmed();
    if (client.isEmpty() || breaksFrame(client))
        return fail(QStringLiteral("invalid client name"));
    // concatenated, not QString::arg(): a "%1" in the password must stay as it is
    const QString frame = u"LOGINC|"_s + c + u'|' + password + u'|' + QString::number(category) + u'|' +
                          client + u"|25|0|1|"_s + QString::number(std::max<qint64>(0, history_from_utc)) +
                          u"|0|"_s;
    return frame.toUtf8() + QByteArray(kCrLf.data(), kCrLf.size());
}

QByteArray settingsDoneFrame(int category)
{
    return QStringLiteral("SDONE|%1|").arg(category).toUtf8() + QByteArray(kCrLf.data(), kCrLf.size());
}

Result<QByteArray> messageFrame(int category, const QString &text)
{
    const QString t = text.trimmed();
    if (t.isEmpty())
        return fail(QStringLiteral("the message is empty"));
    if (breaksFrame(t))
        return fail(QStringLiteral("ON4KST messages cannot contain '|' or line breaks"));
    if (category < kMinCategory || category > kMaxCategory)
        return fail(QStringLiteral("unknown ON4KST chat room %1").arg(category));
    return (u"MSG|"_s + QString::number(category) + u"|0|"_s + t + u"|0|"_s).toUtf8() +
           QByteArray(kCrLf.data(), kCrLf.size());
}

QByteArray probeAnswerFrame()
{
    return {kCrLf.data(), kCrLf.size()};
}

QByteArray probeFrame()
{
    return QByteArrayLiteral("CK|\r\n");
}

} // namespace jetsked::net::kst
