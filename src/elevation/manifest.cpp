// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/elevation/manifest.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <limits>

namespace jetsked::elevation {

namespace {

constexpr QLatin1StringView kFormat{"jetsked-elevation"};
constexpr int kVersion = 1;

QString tr(const char *text)
{
    return QCoreApplication::translate("jetsked::elevation", text);
}

Result<QJsonObject> parseObject(const QByteArray &json)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return fail(tr("invalid JSON: %1").arg(err.errorString()));
    QJsonObject o = doc.object();
    if (o.value(u"format").toString() != kFormat || o.value(u"version").toInt(-1) != kVersion)
        return fail(tr("not a version %1 JetSked elevation file").arg(kVersion));
    return o;
}

bool isSha256(const QString &s)
{
    return s.size() == 64 && std::ranges::all_of(s, [](QChar c) {
               return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
           });
}

bool isInt16(double v)
{
    return v == static_cast<double>(static_cast<int>(v)) && v >= std::numeric_limits<std::int16_t>::min() &&
           v <= std::numeric_limits<std::int16_t>::max();
}

} // namespace

Result<Manifest> parseManifest(const QByteArray &json)
{
    auto obj = parseObject(json);
    if (!obj)
        return std::unexpected(obj.error());
    const QJsonObject &o = *obj;

    Manifest m;
    const auto model = model::parse(o.value(u"model").toString().toStdString());
    if (!model)
        return fail(tr("unknown elevation model \"%1\"").arg(o.value(u"model").toString()));
    m.model = *model;
    m.resolution_arcsec = o.value(u"resolution_arcsec").toInt();
    m.source = o.value(u"source").toString();
    m.generated = o.value(u"generated").toString();

    const QJsonObject tiles = o.value(u"tiles").toObject();
    for (auto it = tiles.begin(); it != tiles.end(); ++it) {
        const auto key = parseTileName(it.key().toStdString());
        const QJsonObject t = it.value().toObject();
        if (!key)
            return fail(tr("invalid tile name \"%1\"").arg(it.key()));
        ManifestTile tile;
        tile.path = t.value(u"path").toString().toStdString();
        if (tile.path != tileRelPath(*key))
            return fail(tr("tile %1 has an unexpected path").arg(it.key()));
        const double bytes = t.value(u"bytes").toDouble(-1);
        if (!(bytes > 0) || bytes > 1e9)
            return fail(tr("tile %1 has an invalid size").arg(it.key()));
        tile.bytes = static_cast<std::uint64_t>(bytes);
        const QString sha = t.value(u"sha256").toString();
        if (!isSha256(sha))
            return fail(tr("tile %1 has an invalid sha256").arg(it.key()));
        tile.sha256 = sha.toStdString();
        const double lo = t.value(u"min").toDouble(0.5);
        const double hi = t.value(u"max").toDouble(0.5);
        if (!isInt16(lo) || !isInt16(hi))
            return fail(tr("tile %1 has an invalid elevation range").arg(it.key()));
        tile.min = static_cast<std::int16_t>(lo);
        tile.max = static_cast<std::int16_t>(hi);
        m.tiles.emplace(*key, std::move(tile));
    }
    return m;
}

Result<MirrorIndex> parseIndex(const QByteArray &json)
{
    auto obj = parseObject(json);
    if (!obj)
        return std::unexpected(obj.error());
    MirrorIndex idx;
    idx.generated = obj->value(u"generated").toString();
    idx.notice = obj->value(u"notice").toString();
    for (const QJsonValue v : obj->value(u"models").toArray()) {
        const QJsonObject e = v.toObject();
        const auto model = model::parse(e.value(u"model").toString().toStdString());
        if (!model)
            continue;
        const QString expected = QString::fromLatin1(model::name(*model)) + QStringLiteral("/manifest.json");
        if (e.value(u"manifest").toString() != expected)
            return fail(tr("model %1 has an unexpected manifest path").arg(expected));
        idx.models.push_back({.model = *model,
                              .manifest = expected,
                              .tiles = static_cast<std::uint64_t>(e.value(u"tiles").toDouble()),
                              .bytes = static_cast<std::uint64_t>(e.value(u"bytes").toDouble())});
    }
    return idx;
}

ManifestDiff diffManifests(const Manifest &old_manifest, const Manifest &new_manifest)
{
    ManifestDiff d;
    for (const auto &[key, tile] : new_manifest.tiles) {
        const auto it = old_manifest.tiles.find(key);
        if (it == old_manifest.tiles.end() || it->second.sha256 != tile.sha256)
            d.fetch.push_back(key);
    }
    for (const auto &[key, tile] : old_manifest.tiles) {
        if (!new_manifest.tiles.contains(key))
            d.remove.push_back(key);
    }
    return d;
}

} // namespace jetsked::elevation
