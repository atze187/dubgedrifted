#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <string>
#include "engine/Sync.h"

using Catch::Matchers::WithinRel;

namespace {
// Sucht eine Stufe ueber ihren Anzeigenamen; -1, wenn es sie nicht gibt.
int findDivision(const std::string& name)
{
    for (int i = 0; i < dd::syncDivisionCount(); ++i)
        if (name == dd::syncDivisionName(i))
            return i;
    return -1;
}
} // namespace

TEST_CASE("sync 1/4 at 120 bpm is 0.5 seconds")
{
    const int i = findDivision("1/4");
    REQUIRE(i >= 0);
    REQUIRE_THAT(dd::syncSeconds(dd::SyncDivision{i}, 120.0), WithinRel(0.5, 1e-12));
}

TEST_CASE("sync 64 bars at 120 bpm is 128 seconds")
{
    const int i = findDivision("64 Bars");
    REQUIRE(i >= 0);
    REQUIRE_THAT(dd::syncSeconds(dd::SyncDivision{i}, 120.0), WithinRel(128.0, 1e-12));
}

TEST_CASE("dotted is 1.5 times, triplet is 2/3")
{
    // Reihenfolge: je Grundlaenge normal, punktiert, Triole.
    REQUIRE(dd::syncDivisionCount() == 36);
    for (int i = 0; i < dd::syncDivisionCount(); i += 3)
    {
        const double normal = dd::syncSeconds(dd::SyncDivision{i}, 100.0);
        const std::string name = dd::syncDivisionName(i);
        REQUIRE(std::string(dd::syncDivisionName(i + 1)).find('.') != std::string::npos);
        REQUIRE(std::string(dd::syncDivisionName(i + 2)).find('T') != std::string::npos);
        REQUIRE_THAT(dd::syncSeconds(dd::SyncDivision{i + 1}, 100.0), WithinRel(normal * 1.5, 1e-12));
        REQUIRE_THAT(dd::syncSeconds(dd::SyncDivision{i + 2}, 100.0), WithinRel(normal * 2.0 / 3.0, 1e-12));
        if (i > 0)
            REQUIRE(normal > dd::syncSeconds(dd::SyncDivision{i - 3}, 100.0));
    }
}

TEST_CASE("sync divisions cover 1/32 up to 64 bars")
{
    const char* required[] = {"1/32", "1/16", "1/8", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars",
                              "8 Bars", "16 Bars", "32 Bars", "64 Bars"};
    for (const char* n : required)
    {
        INFO(n);
        REQUIRE(findDivision(n) >= 0);
    }
    REQUIRE_THAT(dd::syncSeconds(dd::SyncDivision{findDivision("1 Bar")}, 120.0), WithinRel(2.0, 1e-12));
    REQUIRE_THAT(dd::syncSeconds(dd::SyncDivision{findDivision("1/32")}, 120.0), WithinRel(0.0625, 1e-12));
}

TEST_CASE("sync handles out of range index and invalid bpm")
{
    // Index wird begrenzt, ungueltiges Tempo liefert 0 statt NaN/Inf.
    REQUIRE(dd::syncSeconds(dd::SyncDivision{-5}, 120.0) == dd::syncSeconds(dd::SyncDivision{0}, 120.0));
    REQUIRE(dd::syncSeconds(dd::SyncDivision{999}, 120.0) ==
            dd::syncSeconds(dd::SyncDivision{dd::syncDivisionCount() - 1}, 120.0));
    REQUIRE(dd::syncSeconds(dd::SyncDivision{9}, 0.0) == 0.0);
    REQUIRE(dd::syncSeconds(dd::SyncDivision{9}, -10.0) == 0.0);
    REQUIRE(dd::syncSeconds(dd::SyncDivision{9}, std::nan("")) == 0.0);
    REQUIRE(std::string(dd::syncDivisionName(999)) == dd::syncDivisionName(dd::syncDivisionCount() - 1));
}

// Gespeicherter Index (dd.lfoN/randomN/delay.division): Liste ist APPEND-ONLY (siehe Sync.h).
TEST_CASE("sync division table is pinned")
{
    REQUIRE(dd::syncDivisionCount() == 36);
    CHECK(std::string(dd::syncDivisionName(0)) == "1/32");
    CHECK(std::string(dd::syncDivisionName(9)) == "1/4");
    CHECK(std::string(dd::syncDivisionName(10)) == "1/4.");
    CHECK(std::string(dd::syncDivisionName(11)) == "1/4T");
    CHECK(std::string(dd::syncDivisionName(35)) == "64 Bars T");
    CHECK_THAT(dd::syncQuarterNotes(dd::SyncDivision{9}), WithinRel(1.0, 1e-12));
    CHECK_THAT(dd::syncQuarterNotes(dd::SyncDivision{15}), WithinRel(4.0, 1e-12));
    CHECK_THAT(dd::syncQuarterNotes(dd::SyncDivision{0}), WithinRel(0.125, 1e-12));
}
