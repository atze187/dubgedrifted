#include <catch2/catch_test_macros.hpp>
#include "engine/Rng.h"

TEST_CASE("derive gives different streams")
{
    REQUIRE(dd::Rng::derive(1, 0) != dd::Rng::derive(1, 1));
    REQUIRE(dd::Rng::derive(1, 0) != dd::Rng::derive(2, 0));
}

TEST_CASE("rng stays in range and is repeatable")
{
    dd::Rng a(7), b(7);
    for (int i = 0; i < 1000; ++i)
    {
        const float x = a.next01();
        REQUIRE(x >= 0.0f);
        REQUIRE(x <= 1.0f);
        REQUIRE(x == b.next01());
    }
    dd::Rng c(7);
    const float v = c.nextBipolar();
    REQUIRE(v >= -1.0f);
    REQUIRE(v <= 1.0f);
}
