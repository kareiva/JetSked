// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/appcore/watchlist.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/stations/station_db.h"

#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include <map>

using namespace jetsked;
using namespace jetsked::appcore;
using net::wintest::WatchItem;

namespace {

/// Locator centres, plus stored locators for ASADDWATCH without one.
class FakeLookup final : public StationLookup {
public:
    std::map<std::string, std::string, std::less<>> last;
    std::optional<geo::GeoPoint> position(std::string_view, std::string_view loc) override
    {
        return maidenhead::toLatLon(loc);
    }
    std::optional<std::string> lastLocator(std::string_view call) override
    {
        const auto it = last.find(call);
        if (it == last.end())
            return std::nullopt;
        return it->second;
    }
};

Watchlist make(std::vector<WatchlistItem> items = {})
{
    // JO50VS; JN59 is about 220 km away, KO85 (Moscow) about 1700 km
    return Watchlist(
        {.my_position = maidenhead::toLatLon("JO50VS").value(), .path_max_length_km = 1000.0, .max_count = 3},
        std::move(items));
}

} // namespace

TEST_CASE("watchlist: ASWATCHLIST replaces unchecked entries", "[appcore][watchlist]")
{
    FakeLookup lookup;
    auto w = make({{.call = "XX1AA", .loc = "JO62", .checked = true},
                   {.call = "XX2BB", .loc = "JN59", .checked = false},
                   {.call = "XX3CC", .loc = "JO40", .checked = false}});
    const std::vector<WatchItem> in{{.call = "XX2BB", .loc = "JN59"}, {.call = "XX4DD", .loc = "KO85"}};
    CHECK(w.replace(in, lookup));
    // XX1AA stays (checked), XX3CC goes (unchecked, not logged in), XX4DD is new and out of range
    REQUIRE(w.items().size() == 3);
    CHECK(w.items()[0].call == "XX1AA");
    CHECK(w.items()[1].call == "XX2BB");
    CHECK_FALSE(w.items()[1].out_of_range);
    CHECK(w.items()[2].call == "XX4DD");
    CHECK(w.items()[2].out_of_range);
    CHECK_FALSE(w.items()[2].checked);
    CHECK_FALSE(w.replace(in, lookup)); // nothing changes the second time
}

TEST_CASE("watchlist: ASADDWATCH keeps checked only in range", "[appcore][watchlist]")
{
    FakeLookup lookup;
    lookup.last["XX5EE"] = "JN58";
    auto w = make({{.call = "XX2BB", .loc = "JN59", .checked = false}});
    const std::vector<WatchItem> in{{.call = "XX2BB", .loc = "JN59", .checked = true},
                                    {.call = "XX4DD", .loc = "KO85", .checked = true},
                                    {.call = "XX5EE", .loc = "", .checked = true},
                                    {.call = "XX6FF", .loc = "", .checked = true}}; // no locator known
    CHECK(w.add(in, lookup));
    REQUIRE(w.items().size() == 3);
    CHECK(w.items()[0].checked);
    CHECK(w.items()[1].call == "XX4DD");
    CHECK(w.items()[1].out_of_range);
    CHECK_FALSE(w.items()[1].checked); // out of range: never checked
    CHECK(w.items()[2].call == "XX5EE");
    CHECK(w.items()[2].loc == "JN58"); // from the station database
    CHECK(w.anyChecked());
    CHECK(w.checkedItems().size() == 2);

    // an existing entry out of range keeps its checked state
    auto w2 = make({{.call = "XX4DD", .loc = "KO85", .checked = true, .out_of_range = false}});
    const std::vector<WatchItem> off{{.call = "XX4DD", .loc = "KO85", .checked = false}};
    (void)w2.add(off, lookup);
    CHECK(w2.items()[0].checked);
    CHECK(w2.items()[0].out_of_range);
}

TEST_CASE("watchlist: ASREMOVEWATCH", "[appcore][watchlist]")
{
    auto w = make({{.call = "XX1AA", .loc = "JO62", .checked = true},
                   {.call = "XX2BB", .loc = "JN59"},
                   {.call = "XX1AA", .loc = "JO63"}});
    CHECK(w.remove(std::vector<std::string>{"XX1AA"}));
    REQUIRE(w.items().size() == 1);
    CHECK(w.items()[0].call == "XX2BB");
    CHECK_FALSE(w.remove(std::vector<std::string>{"XX9ZZ"}));
    CHECK(w.remove(std::nullopt));
    CHECK(w.items().empty());
    CHECK_FALSE(w.anyChecked());
}

TEST_CASE("watchlist: the shown DX station goes on top", "[appcore][watchlist]")
{
    auto w = make({{.call = "XX1AA", .loc = "JO62AA"},
                   {.call = "XX2BB", .loc = "JN59AA"},
                   {.call = "XX3CC", .loc = "JO40AA"}});
    CHECK(w.insertShown("XX4DD", "KO85AA", 1700.0));
    REQUIRE(w.items().size() == 3); // trimmed to max_count
    CHECK(w.items()[0].call == "XX4DD");
    CHECK(w.items()[0].out_of_range);
    CHECK(w.items()[2].call == "XX2BB");
    CHECK_FALSE(w.insertShown("XX4DD", "KO85AA", 1700.0));
    CHECK(w.setChecked("XX1AA", "JO62AA", true));
    CHECK_FALSE(w.setChecked("XX1AA", "JO62AA", true));
    CHECK(w.setSelected("XX2BB", "JN59AA", true));
    CHECK(w.items()[2].selected);
}

TEST_CASE("watchlist: station database lookup", "[appcore][watchlist]")
{
    const QTemporaryDir dir;
    auto db = stations::StationDatabase::open(stations::StationDatabase::defaultFile(dir.path()));
    REQUIRE(db);
    DatabaseLookup lookup(*db);
    CHECK_FALSE(lookup.lastLocator("XX1AA"));
    const auto p = lookup.position("XX1AA", "JO50VS");
    REQUIRE(p);
    CHECK(*p == maidenhead::toLatLon("JO50VS").value());
    // LocationFindOrCreate stored it
    CHECK(lookup.lastLocator("XX1AA") == std::optional<std::string>("JO50VS"));
}
