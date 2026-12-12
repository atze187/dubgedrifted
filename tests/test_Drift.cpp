#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include "engine/Drift.h"

namespace {
constexpr double kSr = 48000.0;
}

TEST_CASE("drift stays inside its range over one hour simulated")
{
    dd::Drift d;
    d.prepare(kSr, 12345);
    d.setParams(1.0f, 0.7f, 0.0f);
    // Laut Briefing eine Stunde; im Release dauert das 2,9 s (> 2 s), daher gemaess Ruling R6
    // auf 10 Minuten gekuerzt (0,5 s). Der Walk ist stationaer, die Schranke gilt per tanh ohnehin.
    const auto n = static_cast<long long>(kSr) * 600;
    float lo = 1e9f, hi = -1e9f;
    bool finite = true;
    for (long long i = 0; i < n; ++i)
    {
        const float v = d.process();
        finite = finite && std::isfinite(v);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    CHECK(finite);
    CHECK(lo >= -0.7f);
    CHECK(hi <= 0.7f);
    // Der Bereich wird tatsaechlich genutzt, nicht nur ein winziger Ausschnitt.
    CHECK(hi > 0.35f);
    CHECK(lo < -0.35f);
}

TEST_CASE("drift does not stick to the edges")
{
    dd::Drift d;
    d.prepare(kSr, 777);
    d.setParams(2.0f, 1.0f, 0.0f);
    const auto n = static_cast<long long>(kSr) * 1200;
    long long nearEdge = 0;
    for (long long i = 0; i < n; ++i)
        if (std::abs(d.process()) > 0.95f)
            ++nearEdge;
    CHECK(static_cast<double>(nearEdge) / static_cast<double>(n) < 0.10);
}

TEST_CASE("drift is smooth")
{
    dd::Drift d;
    d.prepare(kSr, 99);
    d.setParams(0.1f, 1.0f, 0.0f);
    float prev = d.process();
    float maxStep = 0.0f;
    for (int i = 0; i < static_cast<int>(kSr) * 600; ++i)
    {
        const float v = d.process();
        maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
    }
    CHECK(maxStep < 1e-3f);
}

TEST_CASE("drift same seed same output, different seed differs")
{
    dd::Drift a, b, c;
    a.prepare(kSr, 5);
    b.prepare(kSr, 5);
    c.prepare(kSr, 6);
    a.setParams(1.0f, 1.0f, 0.3f);
    b.setParams(1.0f, 1.0f, 0.3f);
    c.setParams(1.0f, 1.0f, 0.3f);
    bool differs = false;
    for (int i = 0; i < 100000; ++i)
    {
        const float va = a.process();
        CHECK(va == b.process());
        if (va != c.process())
            differs = true;
    }
    CHECK(differs);
}

TEST_CASE("drift sanitizes non-finite parameters")
{
    dd::Drift d;
    d.prepare(kSr, 1);
    d.setParams(1.0f, 0.5f, 0.2f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    d.setParams(nan, inf, -inf);
    for (int i = 0; i < 10000; ++i)
    {
        const float v = d.process();
        REQUIRE(std::isfinite(v));
        REQUIRE(std::abs(v) <= 0.5f);
    }
}
