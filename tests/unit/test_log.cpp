// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/core/log.h"
#include "jetsked/core/logging.h"

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>

TEST_CASE("log handler writes category and message to the file", "[core][log]")
{
    const QTemporaryDir tmp;
    REQUIRE(jetsked::log::install(tmp.path()).has_value());
    qCWarning(jetsked_core) << "hello from the test";
    jetsked::log::uninstall();

    QFile f(tmp.filePath("jetsked.log"));
    REQUIRE(f.open(QIODevice::ReadOnly));
    const QByteArray text = f.readAll();
    CHECK(text.contains("warning [jetsked.core] hello from the test"));
}
