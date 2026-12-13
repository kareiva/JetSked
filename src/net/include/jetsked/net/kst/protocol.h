// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The ON4KST chat's machine interface (TCP port 23001): one UTF-8 line per
// frame, fields separated by '|', each frame ending in '|'. Upstream
// AirScout has no ON4KST client (it only synced its watch list with the
// external wtKST); this is JetSked's own. The frame layouts were taken from
// observing what the GPL-3.0 KST4Contest client (DO5AMF) sends and accepts;
// no code was copied.
//
// Pure functions only: the socket lives in kst::Client.

#include "jetsked/core/result.h"

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringView>

#include <optional>
#include <variant>

namespace jetsked::net::kst {

inline constexpr int kMinCategory = 1;
inline constexpr int kMaxCategory = 12;

/// The server's name of chat room \p category ("144/432 MHz"); empty if
/// out of range. Not translated: these are the rooms' names on ON4KST.
[[nodiscard]] QString categoryName(int category);

/// One chat participant.
struct User {
    QString call; ///< as the server sends it (upper case)
    QString name;
    QString loc;   ///< as sent; may be empty or not a valid locator
    int state = 0; ///< the server's state flags, not interpreted yet
    bool operator==(const User &) const = default;
};

/// One chat message.
struct ChatLine {
    int category = 0;
    QDateTime time_utc;
    QString call; ///< sender; "SERVER" for server notices
    QString name;
    QString text;
    QString to;           ///< addressee; empty for a public message
    bool history = false; ///< replayed by the server after login (CR)
    [[nodiscard]] bool isPublic() const { return to.isEmpty(); }
    bool operator==(const ChatLine &) const = default;
};

namespace event {
/// LOGSTAT|100|…: logged in.
struct LoginAccepted {};
/// LOGSTAT|<code>|<text>|: wrong password, unknown call, …
struct LoginRejected {
    QString reason;
};
/// UA0: one entry of the user list sent after login.
struct UserListed {
    int category = 0;
    User user;
};
/// UA5/UA2: someone entered the room.
struct UserJoined {
    int category = 0;
    User user;
};
/// UR6/UR7: someone left.
struct UserLeft {
    int category = 0;
    QString call;
};
/// UM3: a user's name, locator or state changed (or they are back).
struct UserUpdated {
    int category = 0;
    User user;
};
/// US4: a user's state changed.
struct UserState {
    int category = 0;
    QString call;
    int state = 0;
};
/// LOC: a user's locator changed.
struct LocatorChanged {
    QString call;
    QString loc;
};
/// UE: the end of the user list.
struct UserListEnd {
    int category = 0;
};
/// CH (live) or CR (history): a chat message.
struct Message {
    ChatLine line;
};
/// CK: the server checks that we are still there; answer with an empty line.
struct Probe {};
/// OK: the answer to our own probe.
struct ProbeAnswer {};
/// Anything else: the login prompt, frames JetSked does not use (DX cluster
/// spots, …).
struct Other {
    QString text;
};
} // namespace event

using Event =
    std::variant<event::LoginAccepted, event::LoginRejected, event::UserListed, event::UserJoined,
                 event::UserLeft, event::UserUpdated, event::UserState, event::LocatorChanged,
                 event::UserListEnd, event::Message, event::Probe, event::ProbeAnswer, event::Other>;

/// Parse one received line (without its line ending). Malformed known
/// frames (missing fields, a non-numeric category) come back as Other.
[[nodiscard]] Event parseLine(QStringView line);

/// The login frame. \p history_from_utc: replay the room's messages since
/// then (epoch seconds; 0 lets the server choose). Fails if a field is
/// empty or contains '|' or a line break; the error never contains the
/// password.
[[nodiscard]] Result<QByteArray> loginFrame(const QString &call, const QString &password, int category,
                                            const QString &client_name, qint64 history_from_utc);
/// After LoginAccepted: "send me room \p category".
[[nodiscard]] QByteArray settingsDoneFrame(int category);
/// A message (or a /command) to room \p category. Fails if \p text is
/// empty or contains '|' or a line break.
[[nodiscard]] Result<QByteArray> messageFrame(int category, const QString &text);
/// The answer to the server's probe: an empty line.
[[nodiscard]] QByteArray probeAnswerFrame();
/// Our own probe when the server has been quiet.
[[nodiscard]] QByteArray probeFrame();

} // namespace jetsked::net::kst
