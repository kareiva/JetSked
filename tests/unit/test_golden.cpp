// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "golden.h"

#include <catch2/catch_test_macros.hpp>

using namespace jetsked::test;

TEST_CASE("golden loader reads and validates a file", "[golden]")
{
    auto g = loadGolden("selftest");
    REQUIRE(g.has_value());
    const QJsonArray cases = g->value("cases").toArray();
    REQUIRE(cases.size() == 2);
    for (const auto &c : cases) {
        const QJsonObject in = c.toObject().value("in").toObject();
        const double expected = c.toObject().value("out").toObject().value("sum").toDouble();
        CHECK(closeRel(in.value("a").toDouble() + in.value("b").toDouble(), expected));
    }
}

TEST_CASE("golden loader reports a missing file", "[golden]")
{
    CHECK_FALSE(loadGolden("does-not-exist").has_value());
}

TEST_CASE("tolerances", "[golden]")
{
    CHECK(closeRel(1.0000005, 1.0));
    CHECK_FALSE(closeRel(1.00001, 1.0));
    CHECK(closeHeight(1000.9, 1000.0));
    CHECK_FALSE(closeHeight(1001.1, 1000.0));
}
