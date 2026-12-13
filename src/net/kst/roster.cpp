// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/net/kst/roster.h"

#include <utility>

namespace jetsked::net::kst {

Roster::Roster(int category, QString own_call)
    : m_category(category), m_own_call(std::move(own_call).toUpper())
{}

bool Roster::mine(int category, const QString &call) const
{
    return category == m_category && !call.isEmpty() && call != m_own_call;
}

bool Roster::upsert(int category, const User &u)
{
    if (!mine(category, u.call))
        return false;
    auto [it, inserted] = m_users.try_emplace(u.call, u);
    if (inserted)
        return true;
    if (it->second == u)
        return false;
    it->second = u;
    return true;
}

bool Roster::apply(const Event &e)
{
    if (const auto *l = std::get_if<event::UserListed>(&e))
        return upsert(l->category, l->user);
    if (const auto *j = std::get_if<event::UserJoined>(&e))
        return upsert(j->category, j->user);
    if (const auto *u = std::get_if<event::UserUpdated>(&e))
        return upsert(u->category, u->user);
    if (const auto *g = std::get_if<event::UserLeft>(&e))
        return mine(g->category, g->call) && m_users.erase(g->call) > 0;
    if (const auto *s = std::get_if<event::UserState>(&e)) {
        if (!mine(s->category, s->call))
            return false;
        const auto it = m_users.find(s->call);
        if (it == m_users.end() || it->second.state == s->state)
            return false;
        it->second.state = s->state;
        return true;
    }
    if (const auto *c = std::get_if<event::LocatorChanged>(&e)) {
        // LOC carries no room; it applies to the user wherever they are
        const auto it = m_users.find(c->call);
        if (it == m_users.end() || it->second.loc == c->loc)
            return false;
        it->second.loc = c->loc;
        return true;
    }
    return false;
}

std::vector<User> Roster::users() const
{
    std::vector<User> out;
    out.reserve(m_users.size());
    for (const auto &[call, user] : m_users)
        out.push_back(user);
    return out;
}

std::optional<User> Roster::find(const QString &call) const
{
    const auto it = m_users.find(call.toUpper());
    return it == m_users.end() ? std::nullopt : std::optional<User>(it->second);
}

} // namespace jetsked::net::kst
