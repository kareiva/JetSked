// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/planefeeds/feed_runner.h"

#include "jetsked/aircraft/plane_checker.h"

#include <QCoreApplication>

#include <algorithm>
#include <condition_variable>
#include <mutex>

namespace jetsked::planefeeds {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::planefeeds", text);
}

} // namespace

std::vector<PlaneInfo> acceptReports(const std::vector<PlaneReport> &reports, const FeedArgs &args)
{
    std::vector<PlaneInfo> out;
    for (const PlaneReport &r : reports) {
        if (r.on_ground)
            continue;
        if (aircraft::check(r.plane) != aircraft::Rejection::None)
            continue;
        if (r.plane.alt_m < args.min_alt_m || r.plane.alt_m > args.max_alt_m)
            continue;
        PlaneInfo p = r.plane;
        p.hex = aircraft::normalizedHex(p.hex).value_or(std::string{});
        p.call = aircraft::normalizedCall(p.call).value_or(std::string{});
        out.push_back(std::move(p));
    }
    return out;
}

FeedRunner::FeedRunner(std::unique_ptr<IPlaneFeed> feed, aircraft::PlaneCache &cache)
    : m_feed(std::move(feed)), m_cache(cache)
{}

FeedRunner::~FeedRunner()
{
    stop();
}

FeedStatus FeedRunner::pollOnce(const FeedArgs &args, const std::stop_token &stop)
{
    FeedStatus status;
    auto r = m_feed->poll(args, stop);
    if (!r) {
        status.error = r.error().message;
        return status;
    }
    status.received = r->reports.size();
    if (r->retry_after)
        status.next_poll = *r->retry_after;
    const std::vector<PlaneInfo> planes = acceptReports(r->reports, args);
    status.accepted = planes.size();
    status.updated = m_cache.insertOrUpdateIfNewer(planes);
    return status;
}

Result<void> FeedRunner::start(const FeedArgs &args, std::chrono::seconds interval, bool disclaimer_accepted,
                               StatusFn on_status)
{
    if (!m_feed->disclaimer().isEmpty() && !disclaimer_accepted)
        return fail(tr("the terms of %1 have not been accepted").arg(m_feed->name()));
    stop();
    const std::chrono::seconds every = std::max(interval, m_feed->minimumInterval());
    m_thread = std::jthread([this, args, every, on_status = std::move(on_status)](const std::stop_token &st) {
        m_feed->start(args);
        std::mutex m;
        std::condition_variable_any cv;
        while (!st.stop_requested()) {
            FeedStatus s = pollOnce(args, st);
            const std::chrono::seconds wait = std::max(every, s.next_poll);
            s.next_poll = wait;
            if (on_status && !st.stop_requested())
                on_status(s);
            std::unique_lock lock(m);
            cv.wait_for(lock, st, wait, [] { return false; });
        }
        m_feed->stop();
    });
    return {};
}

void FeedRunner::stop()
{
    if (m_thread.joinable()) {
        m_thread.request_stop();
        m_thread.join();
    }
}

} // namespace jetsked::planefeeds
