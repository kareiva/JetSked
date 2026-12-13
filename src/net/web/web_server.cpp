// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
//
// Port of AirScout/Webserver.cs: bw_Webserver_DoWork (the HttpListener loop)
// and WebserverDeliver.OnDoWork (static files, then the JSON endpoints, then
// 404). Upstream ran one BackgroundWorker per request and, on Windows,
// called netsh to reserve the URL; here QHttpServer answers on the thread
// that started it.

#include "jetsked/net/web/web_server.h"

#include "jetsked/net/logging.h"

#include <QFile>
#include <QHostAddress>
#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponder>
#include <QHttpServerResponse>
#include <QMimeDatabase>
#include <QPointer>
#include <QStringList>
#include <QTcpServer>
#include <QUrl>
#include <QtGlobal>

#include "endpoints.h"

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QHttpHeaders>
#endif

#include <algorithm>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

namespace jetsked::net {

namespace fs = std::filesystem;

namespace {

QHttpServerResponse toResponse(const web::Reply &r)
{
    QHttpServerResponse response(r.mime, r.body, static_cast<QHttpServerResponder::StatusCode>(r.status));
    // upstream: response.Headers.Add(HttpResponseHeader.CacheControl, "no-cache")
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QHttpHeaders headers = response.headers();
    headers.append(QHttpHeaders::WellKnownHeader::CacheControl, "no-cache");
    response.setHeaders(std::move(headers));
#else
    response.addHeader(QByteArrayLiteral("Cache-Control"), QByteArrayLiteral("no-cache"));
#endif
    return response;
}

web::Reply notFound()
{
    // upstream: "Not found!" with status 404
    return {.status = 404, .mime = QByteArrayLiteral("text/html"), .body = QByteArrayLiteral("Not found!")};
}

/// Whether \p p lies inside \p root (both canonical).
bool isInside(const fs::path &p, const fs::path &root)
{
    const auto [r, _] = std::ranges::mismatch(root, p);
    return r == root.end();
}

/// A file below \p wwwroot for the decoded URL path, or nullopt. Never
/// leaves \p wwwroot: ".." segments, backslashes and NUL characters are
/// refused, and symbolic links must resolve inside it.
std::optional<web::Reply> staticFile(const fs::path &wwwroot, QString path)
{
    if (wwwroot.empty())
        return std::nullopt;
    // upstream: parameterless calls and "/" go to index.html
    if (path.isEmpty() || path == u"/")
        path = QStringLiteral("/index.html");
    if (path.contains(QChar(u'\0')) || path.contains(u'\\'))
        return std::nullopt;
    fs::path file = wwwroot;
    for (const QString &segment : path.split(u'/', Qt::SkipEmptyParts)) {
        if (segment == u".." || segment == u".")
            return std::nullopt;
        file /= segment.toStdString();
    }
    std::error_code ec;
    const fs::path root = fs::canonical(wwwroot, ec);
    if (ec)
        return std::nullopt;
    const fs::path canonical = fs::canonical(file, ec);
    if (ec || !isInside(canonical, root) || !fs::is_regular_file(canonical, ec))
        return std::nullopt;
    QFile f(QString::fromStdString(canonical.string()));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    static const QMimeDatabase mimes;
    const QString mime = mimes.mimeTypeForFile(f.fileName(), QMimeDatabase::MatchExtension).name();
    return web::Reply{.status = 200, .mime = mime.toUtf8(), .body = f.readAll()};
}

} // namespace

struct WebServer::Impl {
    Config config;
    std::unique_ptr<web::Endpoints> endpoints;
    std::unique_ptr<QHttpServer> http;
    QPointer<QTcpServer> tcp;

    [[nodiscard]] web::Reply answer(const QHttpServerRequest &request) const
    {
        const QUrl url = request.url();
        const QString path = url.path(QUrl::FullyDecoded);
        if (auto r = endpoints->handle(path, web::parseQuery(url)))
            return std::move(*r);
        if (auto r = staticFile(config.wwwroot, path))
            return std::move(*r);
        return notFound();
    }
};

WebServer::WebServer(Config config) : m_impl(std::make_unique<Impl>())
{
    m_impl->config = std::move(config);
    m_impl->endpoints = std::make_unique<web::Endpoints>(m_impl->config);
}

WebServer::~WebServer()
{
    stop();
}

Result<quint16> WebServer::start()
{
    stop();
    const Settings &s = m_impl->config.service.settings;
    const QString text = s.web_address.trimmed();
    QHostAddress address;
    if (text.compare(u"localhost", Qt::CaseInsensitive) == 0)
        address = QHostAddress(QHostAddress::LocalHost);
    else if (!address.setAddress(text))
        return fail(QStringLiteral("invalid web server address '%1'").arg(text));

    auto http = std::make_unique<QHttpServer>();
    // a QUrl argument matches any path, so every GET/HEAD request lands here
    http->route(QStringLiteral("/<arg>"), QHttpServerRequest::Method::Get | QHttpServerRequest::Method::Head,
                [impl = m_impl.get()](const QUrl & /*path*/, const QHttpServerRequest &request) {
                    return toResponse(impl->answer(request));
                });

    // owned by the HTTP server (Qt parent); listening before bind() works on
    // every Qt version (6.8 refuses to bind a server that does not listen)
    auto *tcp = new QTcpServer(http.get());
    if (!tcp->listen(address, s.web_port))
        return fail(
            QStringLiteral("cannot listen on %1:%2: %3").arg(text).arg(s.web_port).arg(tcp->errorString()));
    static_cast<void>(http->bind(tcp));
    m_impl->http = std::move(http);
    m_impl->tcp = tcp;
    qCInfo(jetsked_net).noquote() << "web server listening on" << text << tcp->serverPort();
    return tcp->serverPort();
}

void WebServer::stop()
{
    if (m_impl->http) {
        qCInfo(jetsked_net) << "web server stopped";
        m_impl->http.reset();
    }
    m_impl->tcp = nullptr;
}

bool WebServer::isListening() const
{
    return m_impl->tcp && m_impl->tcp->isListening();
}

quint16 WebServer::port() const
{
    return isListening() ? m_impl->tcp->serverPort() : 0;
}

} // namespace jetsked::net
