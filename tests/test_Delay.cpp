#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "engine/Sync.h"
#include "engine/fx/DelayBlock.h"

namespace {

constexpr double kPiD = 3.14159265358979323846;
const dd::SyncDivision kQuarter { 9 }; // 1/4

uint32_t lcg(uint32_t& s)
{
    s = s * 1664525u + 1013904223u;
    return s;
}
float noise(uint32_t& s) { return static_cast<float>(lcg(s) >> 8) / 8388608.0f - 1.0f; }

// Freie Zeit, kein Sync, Feedback 0, Tone offen, Wow 0, volles Wet.
void setFree(dd::DelayBlock& d, float time, float fb = 0.0f, float tone = 1.0f, float wow = 0.0f, float wetDry = 1.0f)
{
    d.setParams(time, false, kQuarter, 120.0, fb, tone, wow, wetDry);
}

bool bitEqual(const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

// Impuls bei Sample 0, liefert den Index des groessten Betrags im linken Kanal.
int echoPosition(float timeSeconds, bool sync, double bpm)
{
    dd::DelayBlock d;
    d.prepare(48000.0, 1u);
    d.setParams(timeSeconds, sync, kQuarter, bpm, 0.0f, 1.0f, 0.0f, 1.0f);
    const int n = 48000;
    std::vector<float> l(n, 0.0f), r(n, 0.0f);
    l[0] = r[0] = 1.0f;
    d.process(l.data(), r.data(), n);
    int best = 0;
    for (int i = 0; i < n; ++i)
        if (std::fabs(l[i]) > std::fabs(l[best]))
            best = i;
    return best;
}

std::vector<float> render(uint32_t seed, int n, int chunk, bool resetFirst = false)
{
    dd::DelayBlock d;
    d.prepare(48000.0, seed);
    std::vector<float> l(n), r(n);
    uint32_t s = 7;
    for (int i = 0; i < n; ++i)
    {
        l[i] = 0.5f * noise(s);
        r[i] = 0.5f * noise(s);
    }
    if (resetFirst)
    {
        std::vector<float> a(256, 0.3f), b(256, 0.3f);
        setFree(d, 0.05f, 0.9f, 0.5f, 1.0f, 1.0f);
        d.process(a.data(), b.data(), 256);
        d.reset();
    }
    setFree(d, 0.05f, 0.9f, 0.5f, 1.0f, 0.7f);
    for (int i = 0; i < n; i += chunk)
        d.process(l.data() + i, r.data() + i, std::min(chunk, n - i));
    std::vector<float> out(l);
    out.insert(out.end(), r.begin(), r.end());
    return out;
}

} // namespace

TEST_CASE("impulse echoes at the set time")
{
    const int pos = echoPosition(0.25f, false, 120.0);
    REQUIRE(std::abs(pos - 12000) <= 1);
}

TEST_CASE("feedback 1.1 stays bounded for 60 s")
{
    for (int kind = 0; kind < 2; ++kind)
    {
        dd::DelayBlock d;
        d.prepare(48000.0, 3u);
        setFree(d, 0.3f, 1.1f, 1.0f, 0.5f, 1.0f);
        const int block = 480;
        std::vector<float> l(block), r(block);
        uint32_t s = 11;
        double phase = 0.0;
        float peak = 0.0f;
        bool finite = true;
        for (int b = 0; b < 60 * 100; ++b)
        {
            for (int i = 0; i < block; ++i)
            {
                float v;
                if (kind == 0)
                    v = 0.9f * noise(s);
                else
                {
                    v = 0.9f * static_cast<float>(std::sin(phase));
                    phase += 2.0 * kPiD * 110.0 / 48000.0;
                }
                l[i] = r[i] = v;
            }
            d.process(l.data(), r.data(), block);
            for (int i = 0; i < block; ++i)
            {
                finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
                peak = std::max({ peak, std::fabs(l[i]), std::fabs(r[i]) });
            }
        }
        REQUIRE(finite);
        REQUIRE(peak < 4.0f);
    }
}

TEST_CASE("feedback decays after input stops and feedback is lowered")
{
    dd::DelayBlock d;
    d.prepare(48000.0, 3u);
    setFree(d, 0.1f, 1.1f, 1.0f, 0.0f, 1.0f);
    std::vector<float> l(4800), r(4800);
    uint32_t s = 5;
    for (int b = 0; b < 50; ++b)
    {
        for (int i = 0; i < 4800; ++i)
            l[i] = r[i] = 0.5f * noise(s);
        d.process(l.data(), r.data(), 4800);
    }
    setFree(d, 0.1f, 0.3f, 1.0f, 0.0f, 1.0f);
    float tail = 0.0f;
    for (int b = 0; b < 50; ++b)
    {
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        d.process(l.data(), r.data(), 4800);
        if (b >= 45)
            for (int i = 0; i < 4800; ++i)
                tail = std::max(tail, std::fabs(l[i]));
    }
    REQUIRE(tail < 0.01f);
}

TEST_CASE("equal seed gives bit-identical output, reset restores it")
{
    const auto a = render(42u, 4096, 4096);
    const auto b = render(42u, 4096, 4096);
    const auto c = render(43u, 4096, 4096);
    const auto afterReset = render(42u, 4096, 4096, true);
    REQUIRE(bitEqual(a, b));
    REQUIRE(bitEqual(a, afterReset));
    REQUIRE_FALSE(bitEqual(a, c));
}

TEST_CASE("output is bit-identical across chunk sizes")
{
    const auto ref = render(9u, 4096, 4096);
    for (int chunk : { 1, 7, 64, 333 })
        REQUIRE(bitEqual(ref, render(9u, 4096, chunk)));
}

TEST_CASE("parameter changes on the 16 grid are chunk independent")
{
    auto run = [](int chunk) {
        dd::DelayBlock d;
        d.prepare(48000.0, 5u);
        const int n = 4096;
        std::vector<float> l(n), r(n);
        uint32_t s = 3;
        for (int i = 0; i < n; ++i)
            l[i] = r[i] = 0.5f * noise(s);
        // Alle 16 Samples neue Parameter; process wird in kleineren Stuecken gerufen.
        int pos = 0;
        while (pos < n)
        {
            const int blockEnd = std::min(n, (pos / 16 + 1) * 16);
            if (pos % 16 == 0)
            {
                const float k = static_cast<float>((pos / 16) % 7) / 6.0f;
                d.setParams(0.02f + 0.03f * k, false, kQuarter, 120.0, 0.2f + 0.8f * k, k, 1.0f - k, 0.3f + 0.7f * k);
            }
            const int m = std::min(blockEnd - pos, chunk);
            d.process(l.data() + pos, r.data() + pos, m);
            pos += m;
        }
        std::vector<float> out(l);
        out.insert(out.end(), r.begin(), r.end());
        return out;
    };
    const auto ref = run(16);
    for (int chunk : { 1, 3, 5, 16 })
        REQUIRE(bitEqual(ref, run(chunk)));
}

TEST_CASE("time change glides, no click")
{
    dd::DelayBlock d;
    d.prepare(48000.0, 1u);
    setFree(d, 0.2f);
    const int n = 48000 * 3;
    std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i)
        l[i] = r[i] = 0.5f * static_cast<float>(std::sin(2.0 * kPiD * 220.0 * i / 48000.0));
    d.process(l.data(), r.data(), 48000);
    setFree(d, 0.4f);
    d.process(l.data() + 48000, r.data() + 48000, n - 48000);
    float maxStep = 0.0f;
    for (int i = 4800; i < n - 1; ++i)
        maxStep = std::max(maxStep, std::fabs(l[i + 1] - l[i]));
    REQUIRE(maxStep < 0.1f);
}

TEST_CASE("sync 1/4 at 120 bpm gives 0.5 s")
{
    const int pos = echoPosition(0.1f, true, 120.0);
    REQUIRE(std::abs(pos - 24000) <= 1);
}

TEST_CASE("sync clamps to the maximum delay time")
{
    dd::DelayBlock d;
    d.prepare(48000.0, 1u);
    d.setParams(0.1f, true, dd::SyncDivision { 33 }, 60.0, 0.0f, 1.0f, 0.0f, 1.0f); // weit ueber 10 s
    std::vector<float> l(4800, 0.1f), r(4800, 0.1f);
    d.process(l.data(), r.data(), 4800);
    for (float v : l)
        REQUIRE(std::isfinite(v));
}

TEST_CASE("wetDry 0 is bit-identical to input")
{
    dd::DelayBlock d;
    d.prepare(48000.0, 1u);
    setFree(d, 0.05f, 0.8f, 0.5f, 0.5f, 0.0f);
    std::vector<float> l(2000), r(2000);
    uint32_t s = 21;
    for (int i = 0; i < 2000; ++i)
    {
        l[i] = noise(s);
        r[i] = noise(s);
    }
    const auto l0 = l, r0 = r;
    d.process(l.data(), r.data(), 2000);
    REQUIRE(bitEqual(l, l0));
    REQUIRE(bitEqual(r, r0));
}

TEST_CASE("tempo 0 does not crash and falls back to the free time")
{
    const int pos = echoPosition(0.25f, true, 0.0);
    REQUIRE(std::abs(pos - 12000) <= 1);
    const int pos2 = echoPosition(0.25f, true, std::nan(""));
    REQUIRE(std::abs(pos2 - 12000) <= 1);
}
