// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/aircraft/tar1090_db.h"

#include "jetsked/aircraft/logging.h"
#include "jetsked/aircraft/plane_checker.h"
#include "jetsked/version.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>

#include <array>
#include <chrono>
#include <utility>
#include <zlib.h>

namespace jetsked::aircraft {

namespace {

constexpr qint64 kMaxCompressedBytes = qint64{256} * 1024 * 1024; // the file is ~10 MB
constexpr qint64 kMaxCsvBytes = qint64{1024} * 1024 * 1024;       // ~40 MB today

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::aircraft", text);
}

bool urlAllowed(const QUrl &url)
{
    if (url.scheme() == u"https")
        return true;
    // Plain http only to this machine (the tests' mock server).
    const QHostAddress host(url.host());
    return url.scheme() == u"http" && (host.isLoopback() || url.host() == u"localhost");
}

QByteArray userAgent()
{
    return QByteArrayLiteral("JetSked/") +
           QByteArray(kVersion.data(), static_cast<qsizetype>(kVersion.size()));
}

Timestamp nowSeconds()
{
    return std::chrono::time_point_cast<std::chrono::seconds>(Clock::now());
}

Result<Tar1090Report> import(AircraftDatabase &db, const QByteArray &gz)
{
    auto csv = gunzip(gz, kMaxCsvBytes);
    if (!csv)
        return std::unexpected(csv.error());
    const Tar1090Rows parsed = parseTar1090Csv(*csv, nowSeconds());
    if (parsed.rows.empty())
        return fail(tr("tar1090-db: the file holds no aircraft"));
    auto merged = db.mergeAircraft(parsed.rows);
    if (!merged)
        return std::unexpected(merged.error());
    return Tar1090Report{
        .parsed = parsed.rows.size(), .skipped = parsed.skipped, .imported = *merged, .bytes = gz.size()};
}

} // namespace

QUrl tar1090DbDefaultUrl()
{
    return QUrl(QStringLiteral("https://raw.githubusercontent.com/wiedehopf/tar1090-db/csv/aircraft.csv.gz"));
}

QString tar1090DbAttribution()
{
    return tr("Aircraft registrations and types: tar1090-db by wiedehopf "
              "(https://github.com/wiedehopf/tar1090-db), based on the aircraft database maintained by "
              "Mictronics. Downloaded on request to this computer only; no licence is stated, so JetSked "
              "does not redistribute it.");
}

Result<QByteArray> gunzip(const QByteArray &gz, qint64 max_bytes)
{
    z_stream zs{};
    // 16 + MAX_WBITS: expect a gzip header and trailer.
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK)
        return fail(tr("cannot initialise zlib"));
    QByteArray out;
    std::array<char, std::size_t{64} * 1024> chunk{};
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(gz.constData())); // zlib's API is not const
    zs.avail_in = static_cast<uInt>(gz.size());
    int rc = Z_OK;
    do {
        zs.next_out = reinterpret_cast<Bytef *>(chunk.data());
        zs.avail_out = static_cast<uInt>(chunk.size());
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) {
            inflateEnd(&zs);
            return fail(tr("not a valid gzip file"));
        }
        out.append(chunk.data(), static_cast<qsizetype>(chunk.size() - zs.avail_out));
        if (out.size() > max_bytes) {
            inflateEnd(&zs);
            return fail(tr("the decompressed file is larger than expected"));
        }
        if (rc == Z_OK && zs.avail_in == 0 && zs.avail_out != 0) {
            inflateEnd(&zs);
            return fail(tr("the gzip file is truncated"));
        }
    } while (rc != Z_STREAM_END);
    inflateEnd(&zs);
    return out;
}

Tar1090Rows parseTar1090Csv(const QByteArray &csv, Timestamp stamp)
{
    Tar1090Rows out;
    qsizetype pos = 0;
    while (pos < csv.size()) {
        qsizetype eol = csv.indexOf('\n', pos);
        if (eol < 0)
            eol = csv.size();
        const QByteArray line = csv.mid(pos, eol - pos).trimmed();
        pos = eol + 1;
        if (line.isEmpty())
            continue;
        const QList<QByteArray> f = line.split(';');
        const auto hex = normalizedHex(f.value(0).toStdString());
        if (!hex) {
            ++out.skipped;
            continue;
        }
        out.rows.push_back(AircraftEntry{.hex = *hex,
                                         .call = {},
                                         .reg = f.value(1).trimmed().toStdString(),
                                         .type_code = f.value(2).trimmed().toStdString(),
                                         .last_updated = stamp});
    }
    return out;
}

Tar1090Db::Tar1090Db(QUrl url, QString target_dir) : m_url(std::move(url)), m_dir(std::move(target_dir)) {}

QString Tar1090Db::localFile() const
{
    return QDir(m_dir).filePath(QStringLiteral("aircraft.csv.gz"));
}

Result<Tar1090Report> Tar1090Db::fetch(AircraftDatabase &db, const std::stop_token &stop,
                                       const Progress &progress) const
{
    if (!m_url.isValid() || !urlAllowed(m_url))
        return fail(tr("tar1090-db: the URL must be https"));

    QNetworkAccessManager nam;
    QNetworkRequest req(m_url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    // Follow redirects, but never from https to http.
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(m_timeout_ms);

    QNetworkReply *reply = nam.get(req);
    QByteArray body;
    bool too_big = false;
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        body += reply->readAll();
        if (body.size() > kMaxCompressedBytes) {
            too_big = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, [&](qint64 received, qint64 total) {
        if (progress)
            progress(received, total);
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

    const QString where = m_url.toDisplayString();
    if (stop.stop_requested())
        return fail(tr("cancelled"));
    if (too_big || body.size() > kMaxCompressedBytes)
        return fail(tr("%1: response is larger than expected").arg(where));
    if (reply->error() != QNetworkReply::NoError)
        return fail(QStringLiteral("%1: %2").arg(where, reply->errorString()));
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 0 && status != 200)
        return fail(tr("%1: HTTP status %2").arg(where).arg(status));

    // Check and import before the file replaces an older download.
    auto report = import(db, body);
    if (!report)
        return std::unexpected(report.error());

    if (!QDir().mkpath(m_dir))
        return fail(tr("cannot create %1").arg(m_dir));
    QSaveFile f(localFile());
    if (!f.open(QIODevice::WriteOnly) || f.write(body) != body.size() || !f.commit())
        return fail(tr("cannot write %1: %2").arg(localFile(), f.errorString()));
    QSaveFile a(QDir(m_dir).filePath(QStringLiteral("ATTRIBUTION.txt")));
    const QByteArray text = tar1090DbAttribution().toUtf8() + "\nSource: " + m_url.toEncoded() + '\n';
    if (!a.open(QIODevice::WriteOnly) || a.write(text) != text.size() || !a.commit())
        qCWarning(jetsked_aircraft).noquote() << QStringLiteral("cannot write %1").arg(a.fileName());

    qCInfo(jetsked_aircraft).noquote() << QStringLiteral("tar1090-db: %1 aircraft, %2 imported, %3 skipped")
                                              .arg(report->parsed)
                                              .arg(report->imported)
                                              .arg(report->skipped);
    return report;
}

Result<Tar1090Report> Tar1090Db::importLocal(AircraftDatabase &db) const
{
    QFile f(localFile());
    if (!f.open(QIODevice::ReadOnly))
        return fail(tr("no tar1090-db download in %1").arg(m_dir));
    const QByteArray gz = f.read(kMaxCompressedBytes + 1);
    if (gz.size() > kMaxCompressedBytes)
        return fail(tr("%1 is larger than expected").arg(localFile()));
    return import(db, gz);
}

} // namespace jetsked::aircraft
