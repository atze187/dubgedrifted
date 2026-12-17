#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "engine/fx/FdnReverb.h"
#include "engine/fx/SpaceBlock.h"
#include "TestUtil.h"

namespace {

constexpr double kSr = 48000.0;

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

double rmsOf(const std::vector<float>& x, std::size_t from, std::size_t len)
{
    double s = 0.0;
    for (std::size_t i = from; i < from + len; ++i)
        s += static_cast<double>(x[i]) * x[i];
    return std::sqrt(s / static_cast<double>(len));
}

double toDb(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-30)); }

// Rauschstoss von burstSeconds, danach Stille bis totalSeconds; liefert den linken Kanal.
std::vector<float> burstResponse(float size, float decay, float damping, double sr, float burstSeconds,
                                 float totalSeconds, uint32_t seed = 1u)
{
    dd::FdnReverb rv;
    rv.prepare(sr, seed);
    rv.setParams(size, decay, damping, 1.0f);
    const auto n = static_cast<std::size_t>(totalSeconds * sr);
    const auto burst = static_cast<std::size_t>(burstSeconds * sr);
    std::vector<float> l(n, 0.0f), r(n, 0.0f);
    uint32_t s = 17;
    for (std::size_t i = 0; i < burst; ++i)
    {
        l[i] = 0.5f * noise(s);
        r[i] = 0.5f * noise(s);
    }
    rv.process(l.data(), r.data(), static_cast<int>(n));
    return l;
}

std::vector<float> renderReverb(uint32_t seed, int n, int chunk, bool resetFirst = false)
{
    dd::FdnReverb rv;
    rv.prepare(kSr, seed);
    std::vector<float> l(n), r(n);
    uint32_t s = 7;
    for (int i = 0; i < n; ++i)
    {
        l[i] = 0.5f * noise(s);
        r[i] = 0.5f * noise(s);
    }
    if (resetFirst)
    {
        std::vector<float> a(512, 0.3f), b(512, -0.3f);
        rv.setParams(0.9f, 8.0f, 0.1f, 1.0f);
        rv.setFreeze(true);
        rv.process(a.data(), b.data(), 512);
        rv.setFreeze(false); // Freeze ist ein Parameter: reset uebernimmt ihn ohne Ueberblendung
        rv.reset();
    }
    rv.setParams(0.2f, 1.5f, 0.4f, 0.8f);
    for (int i = 0; i < n; i += chunk)
        rv.process(l.data() + i, r.data() + i, std::min(chunk, n - i));
    std::vector<float> out(l);
    out.insert(out.end(), r.begin(), r.end());
    return out;
}

void setSpace(dd::SpaceBlock& sb, float revMix, float shimMix)
{
    sb.setReverb(0.3f, 2.0f, 0.3f, revMix);
    sb.setShimmer(0.7f, shimMix, 0.8f, 12.0f, 0.7f, 6000.0f);
}

std::vector<float> renderSpace(uint32_t seed, int n, int chunk, bool resetFirst = false)
{
    dd::SpaceBlock sb;
    sb.prepare(kSr, seed);
    std::vector<float> l(n), r(n);
    uint32_t s = 5;
    for (int i = 0; i < n; ++i)
    {
        l[i] = 0.5f * noise(s);
        r[i] = 0.5f * noise(s);
    }
    if (resetFirst)
    {
        std::vector<float> a(700, 0.4f), b(700, 0.2f);
        setSpace(sb, 1.0f, 1.0f);
        sb.setFreeze(true);
        sb.process(a.data(), b.data(), 700);
        sb.setFreeze(false);
        sb.reset();
    }
    setSpace(sb, 0.6f, 0.5f);
    for (int i = 0; i < n; i += chunk)
        sb.process(l.data() + i, r.data() + i, std::min(chunk, n - i));
    std::vector<float> out(l);
    out.insert(out.end(), r.begin(), r.end());
    return out;
}

} // namespace

TEST_CASE("reverb tail decays to below -60 dB after decay time")
{
    // Faktor-2-Toleranz: bei decay/2 noch ueber -60 dB, bei 2 * decay darunter.
    for (float decay : { 1.0f, 2.5f })
    {
        const float burst = 2.0f;
        const auto l = burstResponse(0.5f, decay, 0.0f, kSr, burst, burst + 2.0f * decay + 0.2f);
        const auto win = static_cast<std::size_t>(0.05 * kSr);
        const auto stop = static_cast<std::size_t>(burst * kSr);
        const double ref = rmsOf(l, stop - win, win);
        REQUIRE(ref > 0.01);
        const double half = rmsOf(l, stop + static_cast<std::size_t>(0.5 * decay * kSr), win);
        const double twice = rmsOf(l, stop + static_cast<std::size_t>(2.0 * decay * kSr), win);
        CHECK(toDb(half / ref) > -60.0);
        CHECK(toDb(twice / ref) < -60.0);
    }
}

TEST_CASE("freeze holds level within 1 dB for 30 s")
{
    dd::FdnReverb rv;
    rv.prepare(kSr, 3u);
    rv.setParams(0.5f, 3.0f, 0.3f, 1.0f);
    const int block = 4800; // 0,1 s
    std::vector<float> l(block), r(block);
    uint32_t s = 9;
    for (int b = 0; b < 40; ++b) // 4 s Rauschen
    {
        for (int i = 0; i < block; ++i)
        {
            l[i] = 0.5f * noise(s);
            r[i] = 0.5f * noise(s);
        }
        rv.process(l.data(), r.data(), block);
    }
    rv.setFreeze(true);
    // Erste Haelfte ohne Eingang, zweite Haelfte mit Rauschen: der Eingang muss stumm geschaltet
    // sein, der Pegel haelt in beiden Faellen.
    std::vector<double> windows; // RMS je 0,5 s
    double acc = 0.0;
    int count = 0;
    for (int b = 0; b < 306; ++b) // 30,6 s
    {
        for (int i = 0; i < block; ++i)
        {
            const bool feed = b >= 153;
            l[i] = feed ? 0.5f * noise(s) : 0.0f;
            r[i] = feed ? 0.5f * noise(s) : 0.0f;
        }
        rv.process(l.data(), r.data(), block);
        if (b < 6)
            continue; // Ueberblendung (50 ms) und erste Fenster abwarten
        for (int i = 0; i < block; ++i)
            acc += 0.5 * (static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i]);
        count += block;
        if (count == 24000)
        {
            windows.push_back(std::sqrt(acc / count));
            acc = 0.0;
            count = 0;
        }
    }
    REQUIRE(windows.size() == 60);
    REQUIRE(windows.front() > 0.01);
    for (double w : windows)
        REQUIRE(std::fabs(toDb(w / windows.front())) < 1.0);
}

TEST_CASE("freeze release decays again")
{
    dd::FdnReverb rv;
    rv.prepare(kSr, 4u);
    const float decay = 1.5f;
    rv.setParams(0.5f, decay, 0.2f, 1.0f);
    const int sec = 48000;
    std::vector<float> l(sec), r(sec);
    uint32_t s = 2;
    for (int i = 0; i < sec; ++i)
    {
        l[i] = 0.5f * noise(s);
        r[i] = 0.5f * noise(s);
    }
    rv.process(l.data(), r.data(), sec);
    rv.setFreeze(true);
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    rv.process(l.data(), r.data(), sec); // 1 s eingefroren
    const double frozen = rmsOf(l, sec - 4800, 4800);
    REQUIRE(frozen > 0.01);
    rv.setFreeze(false);
    const int n = static_cast<int>(2.0f * decay * kSr) + 4800;
    std::vector<float> tl(n, 0.0f), tr(n, 0.0f);
    rv.process(tl.data(), tr.data(), n);
    const double after = rmsOf(tl, static_cast<std::size_t>(2.0f * decay * kSr), 2400);
    REQUIRE(toDb(after / frozen) < -60.0);
    // Kein Klick beim Loslassen: die ersten Samples springen nicht.
    float maxStep = 0.0f;
    for (int i = 0; i < 4800; ++i)
        maxStep = std::max(maxStep, std::fabs(tl[i + 1] - tl[i]));
    float frozenStep = 0.0f;
    for (int i = sec - 4800; i < sec - 1; ++i)
        frozenStep = std::max(frozenStep, std::fabs(l[i + 1] - l[i]));
    REQUIRE(maxStep < 1.5f * frozenStep + 1e-6f);
}

TEST_CASE("damping reduces high frequency energy of the tail")
{
    auto hfShare = [](float damping) {
        const auto l = burstResponse(0.5f, 3.0f, damping, kSr, 0.5f, 1.5f);
        const std::vector<float> tail(l.begin() + 48000, l.begin() + 48000 + 16384);
        const auto m = ddtest::magnitudeSpectrum(tail, 16384);
        double hi = 0.0, all = 0.0;
        const double binHz = kSr / 16384.0;
        for (std::size_t k = 1; k < m.size(); ++k)
        {
            const double e = m[k] * m[k];
            all += e;
            if (static_cast<double>(k) * binHz > 4000.0)
                hi += e;
        }
        return hi / all;
    };
    const double open = hfShare(0.0f);
    const double damped = hfShare(0.8f);
    REQUIRE(open > 0.1);
    REQUIRE(damped < 0.25 * open);
}

TEST_CASE("reverb output is bounded for noise input")
{
    for (int kind = 0; kind < 3; ++kind)
    {
        dd::FdnReverb rv;
        rv.prepare(kSr, 8u);
        rv.setParams(kind == 0 ? 1.0f : 0.0f, 60.0f, kind == 2 ? 1.0f : 0.0f, 1.0f);
        const int block = 480;
        std::vector<float> l(block), r(block);
        uint32_t s = 11;
        float peak = 0.0f;
        bool finite = true;
        for (int b = 0; b < 20 * 100; ++b) // 20 s
        {
            if (b == 1000)
                rv.setFreeze(true);
            if (b == 1500)
                rv.setFreeze(false);
            for (int i = 0; i < block; ++i)
            {
                l[i] = noise(s);
                r[i] = noise(s);
            }
            rv.process(l.data(), r.data(), block);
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

TEST_CASE("reverb wet level for white noise is about the input RMS")
{
    for (float decay : { 0.5f, 3.0f, 20.0f })
        for (float damping : { 0.0f, 0.7f })
        {
            dd::FdnReverb rv;
            rv.prepare(kSr, 1u);
            rv.setParams(0.5f, decay, damping, 1.0f);
            const int n = static_cast<int>(kSr) * 8;
            std::vector<float> l(n), r(n);
            uint32_t s = 3;
            for (int i = 0; i < n; ++i)
            {
                l[i] = noise(s);
                r[i] = noise(s);
            }
            const double inRms = rmsOf(l, 0, n);
            rv.process(l.data(), r.data(), n);
            const double outRms = rmsOf(l, static_cast<std::size_t>(n - 96000), 96000);
            INFO("decay " << decay << " damping " << damping << " ratio dB " << toDb(outRms / inRms));
            REQUIRE(std::fabs(toDb(outRms / inRms)) < 3.0);
        }
}

TEST_CASE("reverb works from 44.1 kHz to 192 kHz")
{
    for (double sr : { 44100.0, 96000.0, 192000.0 })
    {
        const float decay = 1.0f;
        const auto l = burstResponse(1.0f, decay, 0.3f, sr, 0.5f, 0.5f + 2.0f * decay + 0.1f);
        const auto win = static_cast<std::size_t>(0.05 * sr);
        const auto stop = static_cast<std::size_t>(0.5 * sr);
        const double ref = rmsOf(l, stop - win, win);
        const double twice = rmsOf(l, stop + static_cast<std::size_t>(2.0 * decay * sr), win);
        bool finite = true;
        for (float v : l)
            finite = finite && std::isfinite(v);
        REQUIRE(finite);
        REQUIRE(ref > 0.01);
        REQUIRE(toDb(twice / ref) < -60.0);
    }
}

TEST_CASE("equal seed equal output")
{
    // FdnReverb
    {
        const auto a = renderReverb(42u, 4096, 4096);
        const auto b = renderReverb(42u, 4096, 4096);
        const auto c = renderReverb(43u, 4096, 4096);
        const auto afterReset = renderReverb(42u, 4096, 4096, true);
        REQUIRE(bitEqual(a, b));
        REQUIRE(bitEqual(a, afterReset));
        REQUIRE_FALSE(bitEqual(a, c));
    }
    // SpaceBlock (Reverb + Shimmer)
    {
        const auto a = renderSpace(42u, 8192, 8192);
        const auto b = renderSpace(42u, 8192, 8192);
        const auto c = renderSpace(43u, 8192, 8192);
        const auto afterReset = renderSpace(42u, 8192, 8192, true);
        REQUIRE(bitEqual(a, b));
        REQUIRE(bitEqual(a, afterReset));
        REQUIRE_FALSE(bitEqual(a, c));
    }
}

TEST_CASE("reverb output is bit-identical across chunk sizes")
{
    const auto ref = renderReverb(9u, 4096, 4096);
    for (int chunk : { 1, 7, 64, 333 })
        REQUIRE(bitEqual(ref, renderReverb(9u, 4096, chunk)));
}

TEST_CASE("space block output is bit-identical across chunk sizes")
{
    const auto ref = renderSpace(9u, 4096, 4096);
    for (int chunk : { 1, 7, 64, 333 })
        REQUIRE(bitEqual(ref, renderSpace(9u, 4096, chunk)));
}

TEST_CASE("reverb and space block parameter changes on the 16 grid are chunk independent")
{
    auto run = [](int chunk, bool space) {
        dd::FdnReverb rv;
        dd::SpaceBlock sb;
        rv.prepare(kSr, 5u);
        sb.prepare(kSr, 5u);
        const int n = 4096;
        std::vector<float> l(n), r(n);
        uint32_t s = 3;
        for (int i = 0; i < n; ++i)
            l[i] = r[i] = 0.5f * noise(s);
        int pos = 0;
        while (pos < n)
        {
            const int blockEnd = std::min(n, (pos / 16 + 1) * 16);
            if (pos % 16 == 0)
            {
                const float k = static_cast<float>((pos / 16) % 7) / 6.0f;
                const bool fr = ((pos / 16) % 50) > 40;
                if (space)
                {
                    sb.setReverb(k, 0.5f + 3.0f * k, 1.0f - k, 0.3f + 0.7f * k);
                    sb.setShimmer(k, 1.0f - k, 0.95f * k, -12.0f + 24.0f * k, k, 1000.0f + 8000.0f * k);
                    sb.setFreeze(fr);
                }
                else
                {
                    rv.setParams(k, 0.5f + 3.0f * k, 1.0f - k, 0.3f + 0.7f * k);
                    rv.setFreeze(fr);
                }
            }
            const int m = std::min(blockEnd - pos, chunk);
            if (space)
                sb.process(l.data() + pos, r.data() + pos, m);
            else
                rv.process(l.data() + pos, r.data() + pos, m);
            pos += m;
        }
        std::vector<float> out(l);
        out.insert(out.end(), r.begin(), r.end());
        return out;
    };
    for (bool space : { false, true })
    {
        const auto ref = run(16, space);
        for (int chunk : { 1, 3, 5, 16 })
            REQUIRE(bitEqual(ref, run(chunk, space)));
    }
}

TEST_CASE("reverb tail level does not jump when decay or size changes")
{
    // Fahne aufbauen (Rauschstoss, decay 3 s, size 0,5), dann zu festem Zeitpunkt umschalten:
    // Fall 0 decay 3 -> 20 s (1 dB), Fall 1 size 0,5 -> 1,0 (3 dB, Linien gleiten).
    for (int kind = 0; kind < 2; ++kind)
    {
        dd::FdnReverb rv;
        rv.prepare(kSr, 6u);
        rv.setParams(0.5f, 3.0f, 0.3f, 1.0f);
        const int burst = 48000;
        const int pre = burst + 9600; // 0,2 s Stille nach dem Stoss
        const int win = 240;          // 5 ms
        const int n = pre + win;
        std::vector<float> l(n, 0.0f), r(n, 0.0f);
        uint32_t s = 19;
        for (int i = 0; i < burst; ++i)
        {
            l[i] = 0.5f * noise(s);
            r[i] = 0.5f * noise(s);
        }
        rv.process(l.data(), r.data(), pre);
        if (kind == 0)
            rv.setParams(0.5f, 20.0f, 0.3f, 1.0f);
        else
            rv.setParams(1.0f, 3.0f, 0.3f, 1.0f);
        rv.process(l.data() + pre, r.data() + pre, win);
        auto stereoRms = [&](int from) {
            double acc = 0.0;
            for (int i = from; i < from + win; ++i)
                acc += 0.5 * (static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i]);
            return std::sqrt(acc / win);
        };
        const double before = stereoRms(pre - win);
        const double after = stereoRms(pre);
        INFO("kind " << kind << " jump dB " << toDb(after / before));
        REQUIRE(before > 0.01);
        CHECK(std::fabs(toDb(after / before)) < (kind == 0 ? 1.0 : 3.0));
    }
}

TEST_CASE("reverb non-finite parameters keep the previous values")
{
    auto run = [](bool injectNan) {
        dd::FdnReverb rv;
        rv.prepare(kSr, 2u);
        rv.setParams(0.4f, 2.0f, 0.3f, 1.0f);
        std::vector<float> l(4096), r(4096);
        uint32_t s = 1;
        for (int i = 0; i < 4096; ++i)
            l[i] = r[i] = 0.5f * noise(s);
        rv.process(l.data(), r.data(), 2048);
        if (injectNan)
            rv.setParams(std::nanf(""), INFINITY, -INFINITY, std::nanf(""));
        else
            rv.setParams(0.4f, 2.0f, 0.3f, 1.0f);
        rv.process(l.data() + 2048, r.data() + 2048, 2048);
        return l;
    };
    const auto a = run(false);
    const auto b = run(true);
    REQUIRE(bitEqual(a, b));
}

TEST_CASE("reverb mix 0 outputs silence")
{
    dd::FdnReverb rv;
    rv.prepare(kSr, 1u);
    rv.setParams(0.5f, 2.0f, 0.3f, 0.0f);
    std::vector<float> l(2000, 0.5f), r(2000, -0.5f);
    rv.process(l.data(), r.data(), 2000);
    for (int i = 0; i < 2000; ++i)
    {
        REQUIRE(l[i] == 0.0f);
        REQUIRE(r[i] == 0.0f);
    }
}

TEST_CASE("parallel block with both mixes 0 is bit-identical to input")
{
    dd::SpaceBlock sb;
    sb.prepare(kSr, 1u);
    setSpace(sb, 0.0f, 0.0f);
    std::vector<float> l(5000), r(5000);
    uint32_t s = 21;
    for (int i = 0; i < 5000; ++i)
    {
        l[i] = noise(s);
        r[i] = noise(s);
    }
    l[10] = -0.0f; // auch das Vorzeichen der Null bleibt erhalten
    const auto l0 = l, r0 = r;
    sb.process(l.data(), r.data(), 1000);
    sb.setFreeze(true);
    sb.process(l.data() + 1000, r.data() + 1000, 4000);
    REQUIRE(bitEqual(l, l0));
    REQUIRE(bitEqual(r, r0));
}

#include "engine/fx/PrimeTable.h"
TEST_CASE("prime table returns the smallest prime at or above the value")
{
    auto reference = [](int v) {
        for (;; ++v)
        {
            bool prime = v >= 2;
            for (int d = 2; prime && d * d <= v; ++d)
                prime = v % d != 0;
            if (prime)
                return v;
        }
    };
    dd::PrimeTable t;
    t.build(32768);
    int wrong = 0;
    for (int v = 0; v <= 32768; ++v)
        wrong += t.next(v) != reference(v);
    CHECK(wrong == 0);
    // Jenseits der Tabelle (und ohne Tabelle) bleibt das Ergebnis richtig.
    CHECK(t.next(40000) == reference(40000));
    CHECK(dd::PrimeTable {}.next(1000) == 1009);
}

TEST_CASE("prime table is kept when rebuilt for the same limit")
{
    // prepare läuft bei einem Preset-Wechsel auf dem Audiothread: kein Neuaufbau, keine Allokation.
    dd::PrimeTable t;
    t.build(4096);
    const int* first = t.data();
    REQUIRE(first != nullptr);
    t.build(4096);
    CHECK(t.data() == first);
}
