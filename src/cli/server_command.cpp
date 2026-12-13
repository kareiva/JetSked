// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

// jetsked-cli server: headless server mode. Answers Win-Test UDP requests
// (ASSETPATH → ASNEAREST) from a plane feed, like upstream AirScout with
// Server_Activate on.

#include "jetsked/aircraft/plane_cache.h"
#include "jetsked/aircraft/plane_checker.h"
#include "jetsked/core/paths.h"
#include "jetsked/net/nearest_service.h"
#include "jetsked/net/web/web_server.h"
#include "jetsked/net/wintest/server.h"
#include "jetsked/planefeeds/feed_runner.h"
#include "jetsked/planefeeds/readsb_feed.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <csignal>
#include <memory>
#include <optional>

#include "commands.h"
#include "elevation_context.h"

namespace jetsked::cli {

namespace {

std::atomic<bool> g_quit{false};

extern "C" void onSignal(int /*sig*/)
{
    g_quit.store(true);
}

std::unique_ptr<planefeeds::IPlaneFeed> feedFrom(const QString &spec)
{
    const qsizetype eq = spec.indexOf(u'=');
    const QString type = eq > 0 ? spec.left(eq) : QStringLiteral("readsb");
    const QUrl url(eq > 0 ? spec.mid(eq + 1) : spec);
    if ((type == u"readsb" || type == u"dump1090" || type == u"tar1090") && url.isValid() &&
        (url.scheme() == u"http" || url.scheme() == u"https"))
        return std::make_unique<planefeeds::ReadsbFeed>(url);
    return nullptr;
}

struct Options {
    QString feed;
    int interval_s = 5;
    std::optional<quint16> udp_port;
    QString name;
    bool sync_kst = false;
    bool udp = true;
    bool web = true;
    std::optional<quint16> web_port;
    QString web_address;
    QString wwwroot;
};

/// share/jetsked/wwwroot: next to the installed binary, then the XDG data
/// directories.
QString findWwwroot()
{
    const QString installed = QDir(QCoreApplication::applicationDirPath())
                                  .absoluteFilePath(QStringLiteral("../share/jetsked/wwwroot"));
    if (QDir(installed).exists(QStringLiteral("index.html")))
        return QDir::cleanPath(installed);
    return QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("jetsked/wwwroot"),
                                  QStandardPaths::LocateDirectory);
}

std::optional<quint16> portValue(const std::optional<QString> &v)
{
    bool ok = false;
    const int p = v ? v->toInt(&ok) : 0;
    if (!ok || p < 0 || p > 65535)
        return std::nullopt;
    return static_cast<quint16>(p);
}

std::optional<Options> parse(const QStringList &args, QTextStream &err)
{
    Options o;
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &a = args[i];
        const auto value = [&] -> std::optional<QString> {
            if (i + 1 >= args.size()) {
                err << "jetsked-cli server: " << a << " needs a value\n";
                return std::nullopt;
            }
            return args[++i];
        };
        if (a == u"--feed") {
            const auto v = value();
            if (!v)
                return std::nullopt;
            o.feed = *v;
        } else if (a == u"--interval") {
            const auto v = value();
            bool ok = false;
            o.interval_s = v ? v->toInt(&ok) : 0;
            if (!ok || o.interval_s < 1)
                return std::nullopt;
        } else if (a == u"--udp-port") {
            const auto v = value();
            bool ok = false;
            const int p = v ? v->toInt(&ok) : 0;
            if (!ok || p < 1 || p > 65535)
                return std::nullopt;
            o.udp_port = static_cast<quint16>(p);
        } else if (a == u"--name") {
            const auto v = value();
            if (!v || v->isEmpty() || v->contains(u' ') || v->contains(u'"'))
                return std::nullopt;
            o.name = *v;
        } else if (a == u"--watchlist-from-kst") {
            o.sync_kst = true;
        } else if (a == u"--no-udp") {
            o.udp = false;
        } else if (a == u"--no-web") {
            o.web = false;
        } else if (a == u"--web-port") {
            o.web_port = portValue(value());
            if (!o.web_port)
                return std::nullopt;
        } else if (a == u"--web-address") {
            const auto v = value();
            if (!v || v->isEmpty())
                return std::nullopt;
            o.web_address = *v;
        } else if (a == u"--wwwroot") {
            const auto v = value();
            if (!v)
                return std::nullopt;
            o.wwwroot = *v;
        } else {
            err << "jetsked-cli server: unknown option " << a << '\n';
            return std::nullopt;
        }
    }
    return o;
}

} // namespace

int runServer(const QStringList &args, QTextStream &out, QTextStream &err)
{
    const QString usage = QStringLiteral(
        "usage: jetsked-cli server [--feed readsb=URL] [--interval SECONDS] [--udp-port PORT]\n"
        "                          [--name NAME] [--watchlist-from-kst] [--no-udp]\n"
        "                          [--no-web] [--web-address ADDR] [--web-port PORT]\n"
        "                          [--wwwroot DIR] [--model M]\n"
        "  Answers Win-Test UDP requests (ASSETPATH -> ASNEAREST) and serves the web\n"
        "  UI and its JSON endpoints until interrupted. Defaults from the settings:\n"
        "  name AS, UDP port 9872 (replies are broadcast to it), web server on\n"
        "  127.0.0.1:9880. Without --feed there are no planes.\n");
    const auto c = common(args, err);
    if (!c)
        return kExitUsage;
    const auto o = parse(c->rest, err);
    if (!o || (!o->udp && !o->web)) {
        err << usage;
        return kExitUsage;
    }

    std::optional<Sources> sources = openSources(*c, err);
    if (!sources)
        err << "jetsked-cli server: continuing on flat terrain (no elevation data)\n";

    auto planes = std::make_shared<aircraft::PlaneCache>();
    std::unique_ptr<planefeeds::FeedRunner> runner;
    if (!o->feed.isEmpty()) {
        auto feed = feedFrom(o->feed);
        if (!feed) {
            err << "jetsked-cli server: unsupported feed '" << o->feed << "'; use readsb=http://...\n";
            return kExitUsage;
        }
        runner = std::make_unique<planefeeds::FeedRunner>(std::move(feed), *planes);
        const planefeeds::FeedArgs fargs{
            .area = {}, .my = {}, .min_alt_m = 0.0, .max_alt_m = aircraft::kMaxAltitudeM};
        // local receivers (the only feed type so far) carry no terms
        if (auto r = runner->start(fargs, std::chrono::seconds{o->interval_s}, false,
                                   [&err](const planefeeds::FeedStatus &s) {
                                       if (!s.error.isEmpty())
                                           err << "jetsked-cli server: feed: " << s.error << '\n'
                                               << Qt::flush;
                                   });
            !r) {
            err << "jetsked-cli server: " << r.error().message << '\n';
            return kExitData;
        }
    }

    net::NearestService::Config sc;
    sc.settings = c->settings;
    sc.model = c->model;
    sc.source = sources ? sources->source.get() : nullptr;
    sc.data_dir = Paths::resolve().data;
    sc.planes = planes;

    std::unique_ptr<net::wintest::Server> udp;
    if (o->udp) {
        net::wintest::Server::Config wc;
        wc.dispatcher.server_name = (o->name.isEmpty() ? c->settings.server_name : o->name).toStdString();
        wc.dispatcher.watchlist_sync_with_kst = o->sync_kst;
        wc.port = o->udp_port.value_or(c->settings.server_udp_port);
        udp = std::make_unique<net::wintest::Server>(wc, net::NearestService(sc));
        if (auto r = udp->start(); !r) {
            err << "jetsked-cli server: " << r.error().message << '\n';
            return kExitData;
        }
        QObject::connect(udp.get(), &net::wintest::Server::nearestSent,
                         [&out](const net::wintest::Message &m) {
                             out << "ASNEAREST -> " << QString::fromStdString(m.dst) << ": "
                                 << QString::fromStdString(m.data) << '\n'
                                 << Qt::flush;
                         });
        out << "Win-Test server " << QString::fromStdString(wc.dispatcher.server_name) << " on UDP port "
            << udp->port() << '\n';
    }

    std::unique_ptr<net::WebServer> web;
    if (o->web) {
        net::WebServer::Config webc;
        webc.service = std::move(sc);
        if (o->web_port)
            webc.service.settings.web_port = *o->web_port;
        if (!o->web_address.isEmpty())
            webc.service.settings.web_address = o->web_address;
        const QString root = o->wwwroot.isEmpty() ? findWwwroot() : o->wwwroot;
        if (root.isEmpty())
            err << "jetsked-cli server: web UI files not found (use --wwwroot); serving JSON only\n";
        webc.wwwroot = root.toStdString();
        const QString feedName = o->feed.isEmpty() ? QString() : QStringLiteral("readsb");
        webc.plane_feeds = [feedName] {
            std::vector<net::WebPlaneFeed> feeds;
            if (!feedName.isEmpty())
                feeds.push_back({.name = feedName, .settings = {}});
            return feeds;
        };
        web = std::make_unique<net::WebServer>(std::move(webc));
        const auto port = web->start();
        if (!port) {
            err << "jetsked-cli server: " << port.error().message << '\n';
            return kExitData;
        }
        const QString address = o->web_address.isEmpty() ? c->settings.web_address : o->web_address;
        out << "web server on http://" << address << ':' << *port << "/\n";
    }
    out << (runner ? "feed " + o->feed.section(u'=', -1) : QStringLiteral("no feed")) << "; Ctrl+C to stop\n"
        << Qt::flush;

    (void)std::signal(SIGINT, onSignal);
    (void)std::signal(SIGTERM, onSignal);
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, [&] {
        if (g_quit.load())
            QCoreApplication::quit();
        planes->removeOlderThan(std::chrono::system_clock::now() - aircraft::PlaneCache::kDefaultTtl);
    });
    poll.start(200);
    QCoreApplication::exec();
    if (udp)
        udp->stop();
    if (web)
        web->stop();
    if (runner)
        runner->stop();
    return kExitOk;
}

} // namespace jetsked::cli
