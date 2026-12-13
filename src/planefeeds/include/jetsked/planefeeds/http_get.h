// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// A small HTTP GET for feeds: explicit library User-Agent (never a browser
// one, no Referer; docs/plane-feeds.md), size and time limits, same-origin
// redirects only, cancellation, and 429/Retry-After reporting.

#include "jetsked/core/result.h"

#include <QByteArray>
#include <QList>
#include <QUrl>

#include <chrono>
#include <optional>
#include <stop_token>
#include <utility>

namespace jetsked::planefeeds {

struct HttpResponse {
    int status = 0;
    QByteArray body;
    std::optional<std::chrono::seconds> retry_after; ///< parsed from 429/503 responses
};

struct HttpLimits {
    qint64 max_bytes = qint64{32} * 1024 * 1024;
    std::chrono::milliseconds timeout{15'000};
};

/// "Qt/<runtime version>": the HTTP library's name, set explicitly because
/// Qt's own default is the browser-like "Mozilla/5.0".
[[nodiscard]] QByteArray feedUserAgent();

/// Extra request headers, e.g. {"Authorization", "Bearer ..."}.
using HttpHeaders = QList<std::pair<QByteArray, QByteArray>>;

/// GET \p url. Fails on network errors and oversized bodies; any HTTP status
/// is returned to the caller.
[[nodiscard]] Result<HttpResponse> httpGet(const QUrl &url, const std::stop_token &stop = {},
                                           const HttpLimits &limits = {}, const HttpHeaders &headers = {});

/// POST \p body (of \p content_type) to \p url; otherwise as httpGet.
[[nodiscard]] Result<HttpResponse> httpPost(const QUrl &url, const QByteArray &body,
                                            const QByteArray &content_type, const std::stop_token &stop = {},
                                            const HttpLimits &limits = {});

/// Seconds from a Retry-After value (delta-seconds or an HTTP date relative
/// to \p now); nullopt if unparsable.
[[nodiscard]] std::optional<std::chrono::seconds> parseRetryAfter(const QByteArray &value,
                                                                  std::chrono::system_clock::time_point now);

} // namespace jetsked::planefeeds
