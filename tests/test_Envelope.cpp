#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include "engine/Envelope.h"

using Catch::Matchers::WithinAbs;

namespace {
constexpr double kSr = 48000.0;

dd::Envelope make(float a, float h, float d, float s, float r)
{
    dd::Envelope e;
    e.prepare(kSr);
    e.setParams({a, h, d, s, r});
    return e;
}
} // namespace

TEST_CASE("attack reaches 1.0 after attack time")
{
    auto e = make(0.01f, 1.0f, 0.1f, 0.5f, 0.1f);
    e.gateOn();
    const int n = 480; // 10 ms
    float v = 0.0f;
    for (int i = 0; i < n - 1; ++i)
        v = e.process();
    REQUIRE(v < 1.0f);
    v = e.process(); // Sample n
    REQUIRE_THAT(v, WithinAbs(1.0, 1e-6));
    REQUIRE(e.process() <= 1.0f);
}

TEST_CASE("attack peaks at 1.0 even without hold and with instant decay")
{
    auto e = make(0.001f, 0.0f, 0.0f, 0.5f, 0.1f);
    e.gateOn();
    float v = 0.0f;
    for (int i = 0; i < 48; ++i)
        v = e.process();
    REQUIRE_THAT(v, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(e.process(), WithinAbs(0.5, 1e-6));
}

TEST_CASE("hold keeps level for hold time")
{
    auto e = make(0.001f, 0.01f, 0.1f, 0.5f, 0.1f);
    e.gateOn();
    for (int i = 0; i < 48; ++i)
        e.process();
    for (int i = 0; i < 480; ++i)
        REQUIRE_THAT(e.process(), WithinAbs(1.0, 1e-6));
    REQUIRE(e.process() < 1.0f); // Decay beginnt
}

TEST_CASE("decay settles on sustain")
{
    auto e = make(0.0f, 0.0f, 0.01f, 0.4f, 0.1f);
    e.gateOn();
    float v = 0.0f;
    for (int i = 0; i < 480 + 1000; ++i)
        v = e.process();
    REQUIRE_THAT(v, WithinAbs(0.4, 1e-6));
    REQUIRE(e.active());
}

TEST_CASE("release returns to 0 and becomes inactive")
{
    auto e = make(0.0f, 0.0f, 0.0f, 0.6f, 0.01f);
    e.gateOn();
    for (int i = 0; i < 10; ++i)
        e.process();
    e.gateOff();
    float prev = 1.0f;
    for (int i = 0; i < 480; ++i)
    {
        const float v = e.process();
        REQUIRE(v <= prev);
        prev = v;
    }
    REQUIRE_THAT(prev, WithinAbs(0.0, 1e-6));
    REQUIRE_FALSE(e.active());
    REQUIRE(e.process() == 0.0f);
}

TEST_CASE("gateOn while active does not restart")
{
    auto e = make(0.01f, 0.0f, 0.02f, 0.5f, 0.1f);
    e.gateOn();
    for (int i = 0; i < 480 + 100; ++i)
        e.process(); // mitten im Decay
    const float before = e.process();
    REQUIRE(before < 1.0f);
    REQUIRE(before > 0.5f);
    e.gateOn();
    const float after = e.process();
    REQUIRE(after < before); // Decay laeuft weiter, kein Neustart des Attack

    // Waehrend Release: neuer Attack ab aktuellem Pegel, kein Sprung
    e.gateOff();
    for (int i = 0; i < 100; ++i)
        e.process();
    const float rel = e.process();
    e.gateOn();
    const float up = e.process();
    REQUIRE(up >= rel);
    REQUIRE(up - rel < 0.01f);
}

TEST_CASE("kill ends within 5 ms")
{
    auto e = make(0.0f, 0.0f, 0.0f, 1.0f, 10.0f);
    e.gateOn();
    e.process();
    e.kill();
    for (int i = 0; i < 240; ++i) // 5 ms bei 48 kHz
        e.process();
    REQUIRE_FALSE(e.active());
    REQUIRE(e.process() == 0.0f);
}

TEST_CASE("zero times do not divide by zero")
{
    auto e = make(0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    e.gateOn();
    for (int i = 0; i < 10; ++i)
        REQUIRE(std::isfinite(e.process()));
    e.gateOff();
    for (int i = 0; i < 10; ++i)
        REQUIRE(std::isfinite(e.process()));
    REQUIRE_FALSE(e.active());
    e.gateOn();
    e.kill();
    for (int i = 0; i < 300; ++i)
        REQUIRE(std::isfinite(e.process()));
}
