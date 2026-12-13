// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The users of one ON4KST chat room, kept up to date from parsed frames.
// A plain value class: kst::Client owns one on its thread.

#include "jetsked/net/kst/protocol.h"

#include <QString>

#include <map>
#include <optional>
#include <vector>

namespace jetsked::net::kst {

class Roster {
public:
    /// Only events for room \p category are applied; \p own_call is left out.
    explicit Roster(int category = 2, QString own_call = {});

    /// Apply one event. Returns true if the user list changed.
    bool apply(const Event &e);
    void clear() { m_users.clear(); }

    /// All users, sorted by call.
    [[nodiscard]] std::vector<User> users() const;
    [[nodiscard]] std::optional<User> find(const QString &call) const;
    [[nodiscard]] std::size_t size() const noexcept { return m_users.size(); }

private:
    bool upsert(int category, const User &u);
    [[nodiscard]] bool mine(int category, const QString &call) const;

    int m_category;
    QString m_own_call;
    std::map<QString, User> m_users;
};

} // namespace jetsked::net::kst
