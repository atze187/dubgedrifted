#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>
#include "engine/Rng.h"
#include "engine/Sync.h"
#include "engine/fx/FxChain.h"
#include "tests/TestUtil.h"

namespace {

constexpr double kSr = 48000.0;
constexpr double kPiD = 3.14159265358979323846;
const dd::SyncDivision kQuarter { 9 };

uint32_t lcg(uint32_t& s)
{
    s = s * 1664525u + 1013904223u;
    return s;
}
float noise(uint32_t& s) { return static_cast<float>(lcg(s) >> 8) / 8388608.0f - 1.0f; }

bool bitEqual(const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

bool allFinite(const std::vector<float>& v)
{
    return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); });
}

// Moderate Einstellungen: alle vier Blöcke hörbar aktiv.
void setActiveParams(dd::FxChain& c)
{
    c.filter().setParams(2000.0f, 0.4f, 0.0f, 0.3f, 1.0f);
    c.texture().setParams(0.5f, 800.0f, 0.3f, 10.0f, 2.0f, 0.3f, 1.0f);
    c.delay().setParams(0.12f, false, kQuarter, 120.0, 0.5f, 0.8f, 0.2f, 0.4f);
    c.space().setReverb(0.6f, 2.0f, 0.4f, 0.3f);
    c.space().setShimmer(0.5f, 0.2f, 0.4f, 12.0f, 0.6f, 6000.0f);
    c.output().setParams(0.0f, 1.0f, 0.0f);
}

// Alle Blöcke praktisch durchlässig (Mix 0).
void setPassParams(dd::FxChain& c)
{
    c.filter().setParams(20000.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    c.texture().setParams(0.0f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f, 0.0f);
    c.delay().setParams(0.1f, false, kQuarter, 120.0, 0.0f, 1.0f, 0.0f, 0.0f);
    c.space().setReverb(0.5f, 1.0f, 0.5f, 0.0f);
    c.space().setShimmer(0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 6000.0f);
}

// Verarbeitet in Stücken fester Größe, schreibt in l/r (in place).
void processChunked(dd::FxChain& c, std::vector<float>& l, std::vector<float>& r, int chunk)
{
    const int n = static_cast<int>(l.size());
    for (int p = 0; p < n; p += chunk)
    {
        const int m = std::min(chunk, n - p);
        c.process(l.data() + p, r.data() + p, m);
    }
}

double energy(const std::vector<float>& l, const std::vector<float>& r, int from, int to)
{
    double e = 0.0;
    for (int i = from; i < to; ++i)
        e += static_cast<double>(l[static_cast<size_t>(i)]) * l[static_cast<size_t>(i)]
             + static_cast<double>(r[static_cast<size_t>(i)]) * r[static_cast<size_t>(i)];
    return e;
}

} // namespace

TEST_CASE("default order is filter texture delay space")
{
    dd::FxChain c;
    c.prepare(kSr, 1u);
    const dd::FxOrder expected { dd::FxBlock::Filter, dd::FxBlock::Texture, dd::FxBlock::Delay, dd::FxBlock::Space };
    REQUIRE(dd::defaultFxOrder() == expected);
    REQUIRE(c.order() == expected);
    REQUIRE(dd::isValidFxOrder(expected));
}

TEST_CASE("invalid order falls back to default")
{
    using dd::FxBlock;
    REQUIRE_FALSE(dd::isValidFxOrder({ FxBlock::Filter, FxBlock::Filter, FxBlock::Delay, FxBlock::Space }));
    REQUIRE_FALSE(dd::isValidFxOrder({ static_cast<FxBlock>(7), FxBlock::Texture, FxBlock::Delay, FxBlock::Space }));

    dd::FxChain c;
    c.prepare(kSr, 1u);
    // Aus der Standardreihenfolge: ungültig bleibt Standard.
    c.setOrder({ FxBlock::Filter, FxBlock::Filter, FxBlock::Delay, FxBlock::Space });
    REQUIRE(c.order() == dd::defaultFxOrder());

    // Aus einer anderen Reihenfolge: ungültig führt zurück zur Standardreihenfolge.
    std::vector<float> l(24000, 0.1f), r(24000, 0.1f);
    c.setOrder({ FxBlock::Space, FxBlock::Delay, FxBlock::Texture, FxBlock::Filter });
    c.process(l.data(), r.data(), 24000);
    REQUIRE(c.order() == dd::FxOrder { FxBlock::Space, FxBlock::Delay, FxBlock::Texture, FxBlock::Filter });
    c.setOrder({ FxBlock::Space, FxBlock::Space, FxBlock::Space, FxBlock::Space });
    c.process(l.data(), r.data(), 24000);
    REQUIRE(c.order() == dd::defaultFxOrder());
}

TEST_CASE("all 24 permutations produce finite output")
{
    std::array<int, 4> p { 0, 1, 2, 3 };
    int count = 0;
    do
    {
        dd::FxChain c;
        c.prepare(kSr, 7u);
        setActiveParams(c);
        dd::FxOrder o;
        for (size_t i = 0; i < 4; ++i)
            o[i] = static_cast<dd::FxBlock>(p[i]);
        c.setOrder(o);
        uint32_t s = 5u;
        std::vector<float> l(24000), r(24000);
        for (size_t i = 0; i < l.size(); ++i)
        {
            l[i] = 0.5f * noise(s);
            r[i] = 0.5f * noise(s);
        }
        processChunked(c, l, r, 256);
        REQUIRE(allFinite(l));
        REQUIRE(allFinite(r));
        REQUIRE(c.order() == o);
        ++count;
    } while (std::next_permutation(p.begin(), p.end()));
    REQUIRE(count == 24);
}

TEST_CASE("order change crossfades without a click")
{
    dd::FxChain c;
    c.prepare(kSr, 3u);
    setActiveParams(c);
    c.texture().setParams(0.5f, 800.0f, 0.3f, 16.0f, 1.0f, 0.0f, 1.0f); // ohne Bitcrush (eigene Stufen)
    c.delay().setParams(0.12f, false, kQuarter, 120.0, 0.0f, 1.0f, 0.0f, 0.0f);
    c.space().setReverb(0.5f, 1.0f, 0.5f, 0.0f);
    c.space().setShimmer(0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 6000.0f);

    const int n = 48000;
    std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i)
        l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] =
            0.5f * static_cast<float>(std::sin(2.0 * kPiD * 220.0 * i / kSr));

    // Einschwingen, dann Umschalten mitten im Signal; Sprünge über den gesamten Lauf messen.
    const int switchAt = 12000;
    std::vector<float> out;
    out.reserve(static_cast<size_t>(n));
    c.process(l.data(), r.data(), switchAt);
    c.setOrder({ dd::FxBlock::Texture, dd::FxBlock::Filter, dd::FxBlock::Space, dd::FxBlock::Delay });
    c.process(l.data() + switchAt, r.data() + switchAt, n - switchAt);
    REQUIRE(c.order() == dd::FxOrder { dd::FxBlock::Texture, dd::FxBlock::Filter, dd::FxBlock::Space, dd::FxBlock::Delay });

    float maxJump = 0.0f;
    for (int i = 4000; i < n; ++i) // die ersten Samples (Filter-Einschwingen) auslassen
    {
        maxJump = std::max(maxJump, std::fabs(l[static_cast<size_t>(i)] - l[static_cast<size_t>(i - 1)]));
        maxJump = std::max(maxJump, std::fabs(r[static_cast<size_t>(i)] - r[static_cast<size_t>(i - 1)]));
    }
    float steady = 0.0f;
    for (int i = 4000; i < switchAt; ++i)
        steady = std::max(steady, std::fabs(l[static_cast<size_t>(i)] - l[static_cast<size_t>(i - 1)]));
    INFO("max jump " << maxJump << " steady-state " << steady);
    REQUIRE(maxJump < 0.05f);
}

TEST_CASE("delay tail survives an order change")
{
    // Messung: Rauschburst 0,1 s, danach Stille. Kette A schaltet nie um, Kette B schaltet am Burst-Ende
    // um (Delay + Reverb wandern an andere Positionen). Energie (L^2 + R^2) im Fenster 100..300 ms nach
    // dem Umschalten (das Duck ist dann mit 80 ms vorbei); B muss > 50 % von A haben.
    const int burst = 4800;
    const int total = burst + 24000;
    auto run = [&](bool change) {
        dd::FxChain c;
        c.prepare(kSr, 11u);
        c.filter().setParams(20000.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        c.texture().setParams(0.0f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f, 0.0f);
        c.delay().setParams(0.1f, false, kQuarter, 120.0, 0.6f, 0.9f, 0.0f, 1.0f);
        c.space().setReverb(0.6f, 3.0f, 0.4f, 0.3f);
        c.space().setShimmer(0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 6000.0f);
        std::vector<float> l(static_cast<size_t>(total), 0.0f), r(static_cast<size_t>(total), 0.0f);
        uint32_t s = 99u;
        for (int i = 0; i < burst; ++i)
        {
            l[static_cast<size_t>(i)] = 0.3f * noise(s);
            r[static_cast<size_t>(i)] = 0.3f * noise(s);
        }
        c.process(l.data(), r.data(), burst);
        if (change)
            c.setOrder({ dd::FxBlock::Space, dd::FxBlock::Delay, dd::FxBlock::Texture, dd::FxBlock::Filter });
        c.process(l.data() + burst, r.data() + burst, total - burst);
        return energy(l, r, burst + 4800, burst + 14400);
    };
    const double eA = run(false);
    const double eB = run(true);
    INFO("energy without switch " << eA << ", with switch " << eB);
    REQUIRE(eA > 1e-6);
    REQUIRE(eB > 0.5 * eA);
}

TEST_CASE("bypass of a block is bit-identical to removing it")
{
    const uint32_t seed = 21u;
    const int n = 48000;
    std::vector<float> in(static_cast<size_t>(n)), inR(static_cast<size_t>(n));
    uint32_t s = 4u;
    for (size_t i = 0; i < in.size(); ++i)
    {
        in[i] = 0.4f * noise(s);
        inR[i] = 0.4f * noise(s);
    }

    // Kette mit Bypass auf Texture (starke Sättigung), Delay ohne Feedback.
    dd::FxChain c;
    c.prepare(kSr, seed);
    c.filter().setParams(3000.0f, 0.3f, 0.0f, 0.2f, 1.0f);
    c.texture().setParams(0.9f, 800.0f, 0.5f, 6.0f, 4.0f, 0.5f, 1.0f);
    c.delay().setParams(0.1f, false, kQuarter, 120.0, 0.0f, 1.0f, 0.0f, 0.5f);
    c.space().setReverb(0.5f, 1.0f, 0.5f, 0.0f);
    c.space().setShimmer(0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 6000.0f);
    c.setBypass(dd::FxBlock::Texture, true);
    std::vector<float> a = in, aR = inR;
    processChunked(c, a, aR, 64);

    // Referenz: dieselben Blöcke ohne Texture, identisch geseedet.
    dd::FilterBlock f;
    dd::DelayBlock d;
    dd::SpaceBlock sp;
    dd::OutputStage o;
    dd::Limiter lim;
    f.prepare(kSr);
    d.prepare(kSr, dd::Rng::derive(seed, dd::FxChain::kDelayStream));
    sp.prepare(kSr, dd::Rng::derive(seed, dd::FxChain::kSpaceStream));
    o.prepare(kSr);
    lim.prepare(kSr);
    f.setParams(3000.0f, 0.3f, 0.0f, 0.2f, 1.0f);
    d.setParams(0.1f, false, kQuarter, 120.0, 0.0f, 1.0f, 0.0f, 0.5f);
    sp.setReverb(0.5f, 1.0f, 0.5f, 0.0f);
    sp.setShimmer(0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 6000.0f);
    std::vector<float> b = in, bR = inR;
    for (int p = 0; p < n; p += 64)
    {
        f.process(b.data() + p, bR.data() + p, 64);
        d.process(b.data() + p, bR.data() + p, 64);
        sp.process(b.data() + p, bR.data() + p, 64);
        o.process(b.data() + p, bR.data() + p, 64);
        for (int i = p; i < p + 64; ++i)
            lim.process(b[static_cast<size_t>(i)], bR[static_cast<size_t>(i)]);
    }

    // Nach Ende des Bypass-Crossfades (20 ms) plus Delay-Zeit: bit-identisch.
    const int from = 24000;
    REQUIRE(std::memcmp(a.data() + from, b.data() + from, static_cast<size_t>(n - from) * sizeof(float)) == 0);
    REQUIRE(std::memcmp(aR.data() + from, bR.data() + from, static_cast<size_t>(n - from) * sizeof(float)) == 0);
}

TEST_CASE("limiter keeps output below -0.3 dBFS")
{
    dd::FxChain c;
    c.prepare(kSr, 5u);
    setActiveParams(c);
    c.output().setParams(0.0f, 1.0f, 12.0f);
    uint32_t s = 77u;
    std::vector<float> l(48000), r(48000);
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = 10.0f * noise(s); // +20 dBFS
        r[i] = 10.0f * noise(s);
    }
    processChunked(c, l, r, 128);
    REQUIRE(allFinite(l));
    REQUIRE(allFinite(r));
    float peak = 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
        peak = std::max({ peak, std::fabs(l[i]), std::fabs(r[i]) });
    REQUIRE(peak <= dd::kLimiterCeiling);
    REQUIRE(peak > 0.5f); // und die Stufe ist nicht einfach stumm
}

TEST_CASE("output stage width 0 is mono")
{
    dd::OutputStage o;
    o.prepare(kSr);
    o.setParams(0.0f, 0.0f, 0.0f);
    uint32_t s = 3u;
    std::vector<float> l(2000), r(2000);
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = noise(s);
        r[i] = noise(s);
    }
    o.process(l.data(), r.data(), 2000);
    for (size_t i = 0; i < l.size(); ++i)
        REQUIRE(l[i] == r[i]);
    REQUIRE(ddtest::rms(l) > 0.1);
}

TEST_CASE("output stage width 1 keeps stereo")
{
    dd::OutputStage o;
    o.prepare(kSr);
    o.setParams(0.0f, 1.0f, 0.0f);
    uint32_t s = 3u;
    std::vector<float> l(2000), r(2000);
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = noise(s);
        r[i] = noise(s);
    }
    const auto l0 = l;
    const auto r0 = r;
    o.process(l.data(), r.data(), 2000);
    REQUIRE(bitEqual(l, l0));
    REQUIRE(bitEqual(r, r0));
}

TEST_CASE("output stage pan and volume")
{
    dd::OutputStage o;
    o.prepare(kSr);
    o.setParams(1.0f, 1.0f, -6.0f);
    std::vector<float> l(256, 1.0f), r(256, 1.0f);
    o.process(l.data(), r.data(), 256);
    REQUIRE(std::fabs(l[255]) < 1e-5f);                    // hart rechts: links stumm
    REQUIRE(std::fabs(r[255] - 0.501187f) < 1e-3f);        // -6 dB
    o.setParams(0.5f, 1.0f, 0.0f);
    std::fill(l.begin(), l.end(), 1.0f);
    std::fill(r.begin(), r.end(), 1.0f);
    o.process(l.data(), r.data(), 256);
    REQUIRE(r[255] == 1.0f);
    REQUIRE(std::fabs(l[255] - std::cos(0.25f * 3.14159265f)) < 1e-5f);
    o.setParams(0.0f, 1.0f, -60.0f);
    std::fill(l.begin(), l.end(), 1.0f);
    o.process(l.data(), r.data(), 256);
    REQUIRE(l[255] == 0.0f);
}

TEST_CASE("non-finite input never poisons the chain")
{
    dd::FxChain c;
    c.prepare(kSr, 9u);
    setActiveParams(c);
    c.delay().setParams(0.05f, false, kQuarter, 120.0, 0.9f, 1.0f, 0.0f, 1.0f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    uint32_t s = 13u;
    std::vector<float> l(48000), r(48000);
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = 0.3f * noise(s);
        r[i] = 0.3f * noise(s);
    }
    l[3000] = nan;
    r[3100] = inf;
    l[3200] = -inf;
    r[3300] = nan;
    processChunked(c, l, r, 100);
    REQUIRE(allFinite(l));
    REQUIRE(allFinite(r));
    REQUIRE(c.nonFiniteEvents() == 0);

    // Später mit sauberem Eingang weiterhin endlich.
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = 0.3f * noise(s);
        r[i] = 0.3f * noise(s);
    }
    processChunked(c, l, r, 100);
    REQUIRE(allFinite(l));
    REQUIRE(allFinite(r));
}

namespace {
// Testdouble: vergiftet einmalig die Ausgabe des Delay-Blocks.
class PoisoningChain : public dd::FxChain
{
public:
    bool armed = false;

protected:
    void runBlock(dd::FxBlock block, float* l, float* r, int n) override
    {
        dd::FxChain::runBlock(block, l, r, n);
        if (armed && block == dd::FxBlock::Delay)
        {
            l[0] = std::numeric_limits<float>::quiet_NaN();
            armed = false;
        }
    }
};
} // namespace

TEST_CASE("a block that produces NaN is reset and the chain recovers")
{
    PoisoningChain c;
    c.prepare(kSr, 9u);
    setActiveParams(c);
    uint32_t s = 2u;
    std::vector<float> l(24000), r(24000);
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = 0.3f * noise(s);
        r[i] = 0.3f * noise(s);
    }
    c.armed = true;
    processChunked(c, l, r, 64);
    REQUIRE(allFinite(l));
    REQUIRE(allFinite(r));
    REQUIRE(c.nonFiniteEvents() == 1);
    // Weiter mit sauberem Eingang: weiterhin endlich, keine neuen Ereignisse.
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = 0.3f * noise(s);
        r[i] = 0.3f * noise(s);
    }
    processChunked(c, l, r, 64);
    REQUIRE(allFinite(l));
    REQUIRE(allFinite(r));
    REQUIRE(c.nonFiniteEvents() == 1);
}

TEST_CASE("chain output is independent of block size incl. order change and bypass")
{
    const int n = 8192;
    auto render = [&](int chunk) {
        dd::FxChain c;
        c.prepare(kSr, 17u);
        setActiveParams(c);
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        uint32_t s = 8u;
        for (int i = 0; i < n; ++i)
        {
            l[static_cast<size_t>(i)] = 0.3f * noise(s) + 0.2f * static_cast<float>(std::sin(2.0 * kPiD * 330.0 * i / kSr));
            r[static_cast<size_t>(i)] = 0.3f * noise(s);
        }
        auto event = [&](int at) {
            switch (at)
            {
            case 1000: c.setOrder({ dd::FxBlock::Space, dd::FxBlock::Texture, dd::FxBlock::Filter, dd::FxBlock::Delay }); break;
            case 1500: c.output().setParams(0.3f, 1.5f, -3.0f); break;
            case 2000: c.setBypass(dd::FxBlock::Texture, true); break;
            case 5000: c.setBypass(dd::FxBlock::Texture, false); break;
            case 6000: c.setOrder({ dd::FxBlock::Delay, dd::FxBlock::Filter, dd::FxBlock::Space, dd::FxBlock::Texture }); break;
            default: break;
            }
        };
        const std::array<int, 6> marks { 1000, 1500, 2000, 5000, 6000, n };
        int pos = 0;
        for (int mark : marks)
        {
            while (pos < mark)
            {
                const int m = std::min(chunk, mark - pos);
                c.process(l.data() + pos, r.data() + pos, m);
                pos += m;
            }
            event(mark);
        }
        l.insert(l.end(), r.begin(), r.end());
        return l;
    };
    const auto ref = render(4096);
    REQUIRE(allFinite(ref));
    for (int chunk : { 1, 7, 64, 333 })
    {
        INFO("chunk " << chunk);
        REQUIRE(bitEqual(render(chunk), ref));
    }
}
