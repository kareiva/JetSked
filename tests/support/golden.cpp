// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "golden.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QStringLiteral>

namespace jetsked::test {

QString dataPath(const QString &relative)
{
    return QDir(QStringLiteral(JETSKED_TEST_DATA_DIR)).filePath(relative);
}

Result<QJsonObject> loadGolden(const QString &name)
{
    const QString path = dataPath(QStringLiteral("golden/%1.json").arg(name));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("cannot open golden file %1").arg(path));

    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError)
        return fail(QStringLiteral("%1: %2 at offset %3").arg(path, error.errorString()).arg(error.offset));
    if (!doc.isObject())
        return fail(QStringLiteral("%1: top level must be an object").arg(path));

    const QJsonObject root = doc.object();
    for (const char *key : {"source", "function"}) {
        if (!root.value(QLatin1StringView(key)).isString())
            return fail(QStringLiteral("%1: missing string \"%2\"").arg(path, QLatin1StringView(key)));
    }
    if (!root.value(QLatin1StringView("cases")).isArray())
        return fail(QStringLiteral("%1: missing array \"cases\"").arg(path));
    return root;
}

} // namespace jetsked::test
