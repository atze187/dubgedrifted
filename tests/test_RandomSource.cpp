#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <vector>
#include "engine/RandomSource.h"

namespace {
constexpr double kSr = 48000.0;
}

TEST_CASE("sample and hold holds between clock ticks")
{
    dd::RandomSource r;
    r.prepare(kSr, 42);
    r.setParams(false, 10.0f, false, dd::SyncDivision{9}, 0.0f); // 10 Hz: Tick alle 4800 Samples
    std::vector<float> out;
    for (int i = 0; i < 48000; ++i)
        out.push_back(r.process(120.0));
    int changes = 0;
    int longestHold = 0, hold = 0;
    for (std::size_t i = 1; i < out.size(); ++i)
    {
        REQUIRE(std::abs(out[i]) <= 1.0f);
        if (out[i] != out[i - 1])
        {
            ++changes;
            hold = 0;
        }
        else
            longestHold = std::max(longestHold, ++hold);
    }
    CHECK(changes >= 9);
    CHECK(changes <= 11);
    CHECK(longestHold >= 4790);
}

TEST_CASE("sample and hold follows tempo sync")
{
    dd::RandomSource r;
    r.prepare(kSr, 42);
    r.setParams(false, 1.0f, true, dd::SyncDivision{9}, 0.0f); // 1/4 bei 120 bpm = 0,5 s
    int changes = 0;
    float prev = r.process(120.0);
    for (int i = 1; i < 48000 * 4; ++i)
    {
        const float v = r.process(120.0);
        if (v != prev)
            ++changes;
        prev = v;
    }
    CHECK(changes >= 7);
    CHECK(changes <= 9);
}

TEST_CASE("slew never jumps")
{
    dd::RandomSource r;
    r.prepare(kSr, 7);
    r.setParams(true, 20.0f, false, dd::SyncDivision{9}, 0.05f);
    float prev = r.process(120.0);
    float maxStep = 0.0f;
    for (int i = 0; i < 48000 * 10; ++i)
    {
        const float v = r.process(120.0);
        REQUIRE(std::abs(v) <= 1.0f);
        maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
    }
    CHECK(maxStep < 1e-3f);
    CHECK(maxStep > 0.0f);
}

TEST_CASE("trigger forces a new value")
{
    dd::RandomSource r;
    r.prepare(kSr, 11);
    r.setParams(false, 0.01f, false, dd::SyncDivision{9}, 0.0f); // Tick erst nach 100 s
    std::set<float> values;
    float v = r.process(120.0);
    values.insert(v);
    for (int i = 0; i < 20; ++i)
    {
        r.trigger();
        const float nv = r.process(120.0);
        CHECK(nv != v);
        v = nv;
        values.insert(v);
        for (int k = 0; k < 100; ++k)
            CHECK(r.process(120.0) == v);
    }
    CHECK(values.size() > 15);
}

TEST_CASE("slew trigger glides to the new value")
{
    dd::RandomSource r;
    r.prepare(kSr, 11);
    r.setParams(true, 0.01f, false, dd::SyncDivision{9}, 0.05f);
    float prev = r.process(120.0);
    float maxStep = 0.0f;
    for (int t = 0; t < 10; ++t)
    {
        r.trigger();
        for (int i = 0; i < 24000; ++i)
        {
            const float v = r.process(120.0);
            maxStep = std::max(maxStep, std::abs(v - prev));
            prev = v;
        }
    }
    CHECK(maxStep < 1e-3f);
}

TEST_CASE("same seed same output")
{
    dd::RandomSource a, b;
    a.prepare(kSr, 5);
    b.prepare(kSr, 5);
    for (bool slew : {false, true})
    {
        a.setParams(slew, 15.0f, false, dd::SyncDivision{9}, 0.02f);
        b.setParams(slew, 15.0f, false, dd::SyncDivision{9}, 0.02f);
        for (int i = 0; i < 100000; ++i)
            REQUIRE(a.process(120.0) == b.process(120.0));
    }
}

TEST_CASE("random source never produces NaN for invalid bpm")
{
    dd::RandomSource r;
    r.prepare(kSr, 3);
    r.setParams(false, 10.0f, true, dd::SyncDivision{9}, 0.0f);
    const double bad[] = {0.0, -120.0, std::numeric_limits<double>::quiet_NaN(),
                          std::numeric_limits<double>::infinity()};
    for (double bpm : bad)
    {
        int changes = 0;
        float prev = r.process(bpm);
        for (int i = 0; i < 48000; ++i)
        {
            const float v = r.process(bpm);
            REQUIRE(std::isfinite(v));
            REQUIRE(std::abs(v) <= 1.0f);
            if (v != prev)
                ++changes;
            prev = v;
        }
        CHECK(changes >= 8); // laeuft frei mit 10 Hz weiter
    }
}

TEST_CASE("random source sanitizes non-finite parameters")
{
    dd::RandomSource r;
    r.prepare(kSr, 3);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    r.setParams(true, nan, false, dd::SyncDivision{9}, nan);
    for (int i = 0; i < 10000; ++i)
        REQUIRE(std::isfinite(r.process(120.0)));
}
