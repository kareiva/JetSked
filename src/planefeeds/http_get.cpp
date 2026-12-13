// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/planefeeds/http_get.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QtVersion>

namespace jetsked::planefeeds {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::planefeeds", text);
}

} // namespace

QByteArray feedUserAgent()
{
    return QByteArrayLiteral("Qt/") + QByteArray(qVersion());
}

std::optional<std::chrono::seconds> parseRetryAfter(const QByteArray &value,
                                                    std::chrono::system_clock::time_point now)
{
    const QByteArray v = value.trimmed();
    if (v.isEmpty())
        return std::nullopt;
    bool ok = false;
    const long long secs = v.toLongLong(&ok);
    if (ok)
        return secs >= 0 ? std::optional(std::chrono::seconds{secs}) : std::nullopt;
    // an HTTP date ends in "GMT", which Qt's RFC 2822 parser does not accept
    QString text = QString::fromLatin1(v);
    if (text.endsWith(u"GMT"))
        text = text.left(text.size() - 3) + QStringLiteral("+0000");
    const QDateTime when = QDateTime::fromString(text, Qt::RFC2822Date);
    if (!when.isValid())
        return std::nullopt;
    const auto now_s = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    return std::chrono::seconds{std::max<long long>(0, when.toSecsSinceEpoch() - now_s)};
}

namespace {

Result<HttpResponse> send(const QUrl &url, const QByteArray *post_body, const QByteArray &content_type,
                          const std::stop_token &stop, const HttpLimits &limits, const HttpHeaders &headers)
{
    if (!url.isValid() || (url.scheme() != u"http" && url.scheme() != u"https"))
        return fail(tr("not an http(s) URL: %1").arg(url.toDisplayString()));
    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, feedUserAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    req.setTransferTimeout(static_cast<int>(limits.timeout.count()));
    for (const auto &[name, value] : headers)
        req.setRawHeader(name, value);
    if (post_body)
        req.setHeader(QNetworkRequest::ContentTypeHeader, content_type);

    QNetworkReply *reply = post_body ? nam.post(req, *post_body) : nam.get(req);
    QByteArray body;
    bool too_big = false;
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        body += reply->readAll();
        if (body.size() > limits.max_bytes) {
            too_big = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (stop.stop_requested())
            reply->abort();
    });
    poll.start(100);
    if (!reply->isFinished())
        loop.exec();
    body += reply->readAll();
    reply->deleteLater();

    if (stop.stop_requested())
        return fail(tr("cancelled"));
    if (too_big || body.size() > limits.max_bytes)
        return fail(tr("%1: response is larger than expected").arg(url.toDisplayString()));
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 0)
        return fail(QStringLiteral("%1: %2").arg(url.toDisplayString(), reply->errorString()));
    HttpResponse out{.status = status, .body = std::move(body), .retry_after = std::nullopt};
    if (status == 429 || status == 503)
        out.retry_after = parseRetryAfter(reply->rawHeader("Retry-After"), std::chrono::system_clock::now());
    return out;
}

} // namespace

Result<HttpResponse> httpGet(const QUrl &url, const std::stop_token &stop, const HttpLimits &limits,
                             const HttpHeaders &headers)
{
    return send(url, nullptr, {}, stop, limits, headers);
}

Result<HttpResponse> httpPost(const QUrl &url, const QByteArray &body, const QByteArray &content_type,
                              const std::stop_token &stop, const HttpLimits &limits)
{
    return send(url, &body, content_type, stop, limits, {});
}

} // namespace jetsked::planefeeds
