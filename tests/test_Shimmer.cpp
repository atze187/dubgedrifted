#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "engine/fx/FdnReverb.h"
#include "engine/fx/PitchShifter.h"
#include "engine/fx/ShimmerReverb.h"
#include "engine/fx/SpaceBlock.h"
#include "TestUtil.h"

namespace {

constexpr double kSr = 48000.0;
constexpr double kPiD = 3.14159265358979323846;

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

// Frequenz der groessten Spektrallinie (mit parabolischer Interpolation).
double peakFrequency(const std::vector<float>& x, double sr)
{
    const std::size_t n = 16384;
    const std::vector<float> seg(x.end() - static_cast<std::ptrdiff_t>(n), x.end());
    const auto m = ddtest::magnitudeSpectrum(seg, n);
    std::size_t best = 1;
    for (std::size_t k = 1; k + 1 < m.size(); ++k)
        if (m[k] > m[best])
            best = k;
    const double a = m[best - 1], b = m[best], c = m[best + 1];
    const double off = 0.5 * (a - c) / (a - 2.0 * b + c);
    return (static_cast<double>(best) + off) * sr / static_cast<double>(n);
}

std::vector<float> shiftSine(float semitones, double hz)
{
    dd::PitchShifter ps;
    ps.prepare(kSr, 1u);
    ps.setSemitones(semitones);
    const int n = 48000;
    std::vector<float> in(n), out(n);
    for (int i = 0; i < n; ++i)
        in[i] = 0.5f * static_cast<float>(std::sin(2.0 * kPiD * hz * i / kSr));
    ps.process(in.data(), out.data(), n);
    return out;
}

std::vector<float> renderShimmer(uint32_t seed, int n, int chunk)
{
    dd::ShimmerReverb sh;
    sh.prepare(kSr, seed);
    sh.setParams(0.8f, 1.0f, 0.9f, 12.0f, 0.6f, 7000.0f);
    std::vector<float> l(n), r(n);
    uint32_t s = 13;
    for (int i = 0; i < n; ++i)
    {
        l[i] = 0.5f * noise(s);
        r[i] = 0.5f * noise(s);
    }
    for (int i = 0; i < n; i += chunk)
        sh.process(l.data() + i, r.data() + i, std::min(chunk, n - i));
    std::vector<float> out(l);
    out.insert(out.end(), r.begin(), r.end());
    return out;
}

} // namespace

TEST_CASE("pitch shifter +12 doubles the frequency")
{
    const double f = peakFrequency(shiftSine(12.0f, 440.0), kSr);
    INFO("peak " << f);
    REQUIRE(std::fabs(f - 880.0) < 0.02 * 880.0);
}

TEST_CASE("pitch shifter -12 halves the frequency")
{
    // Abwaerts entstehen Seitenbaender im Abstand der Grain-Rate (12,5 Hz); geprueft wird die
    // Energie im Band um 220 Hz gegen das Band um 440 Hz.
    const auto out = shiftSine(-12.0f, 440.0);
    const std::vector<float> seg(out.end() - 16384, out.end());
    const auto m = ddtest::magnitudeSpectrum(seg, 16384);
    auto band = [&](double lo, double hi) {
        double e = 0.0;
        for (std::size_t k = 0; k < m.size(); ++k)
        {
            const double f = static_cast<double>(k) * kSr / 16384.0;
            if (f >= lo && f <= hi)
                e += m[k] * m[k];
        }
        return e;
    };
    const double low = band(190.0, 250.0);
    const double orig = band(410.0, 470.0);
    INFO("low " << low << " orig " << orig);
    REQUIRE(low > 100.0 * orig);
}

TEST_CASE("pitch shifter 0 semitones is nearly transparent")
{
    for (uint32_t seed : { 1u, 2u, 77u })
    {
        dd::PitchShifter ps;
        ps.prepare(kSr, seed);
        ps.setSemitones(0.0f);
        const int n = 24000;
        std::vector<float> in(n), out(n);
        uint32_t s = 4;
        float lp = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            lp += 0.3f * (noise(s) - lp); // leicht tiefpassgefiltertes Rauschen
            in[i] = lp;
        }
        ps.process(in.data(), out.data(), n);
        // Feste interne Latenz kompensieren: beste Verschiebung bis 50 ms suchen.
        double best = -1.0;
        for (int lag = 0; lag < 2400; ++lag)
        {
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (int i = 4000; i < n; ++i)
            {
                const double x = in[static_cast<std::size_t>(i - lag)];
                const double y = out[static_cast<std::size_t>(i)];
                xy += x * y;
                xx += x * x;
                yy += y * y;
            }
            best = std::max(best, xy / std::sqrt(xx * yy));
        }
        INFO("seed " << seed << " correlation " << best);
        REQUIRE(best > 0.95);
    }
}

TEST_CASE("pitch shifter is bounded and finite over the whole range")
{
    for (float st : { -24.0f, -7.0f, 5.0f, 24.0f })
    {
        dd::PitchShifter ps;
        ps.prepare(kSr, 3u);
        ps.setSemitones(st);
        std::vector<float> in(20000), out(20000);
        uint32_t s = 8;
        for (auto& v : in)
            v = noise(s);
        ps.process(in.data(), out.data(), 20000);
        for (float v : out)
        {
            REQUIRE(std::isfinite(v));
            REQUIRE(std::fabs(v) <= 1.5f);
        }
    }
}

TEST_CASE("shimmer feedback 0.95 stays bounded for 60 s")
{
    for (int kind = 0; kind < 2; ++kind)
    {
        dd::ShimmerReverb sh;
        sh.prepare(kSr, 3u);
        sh.setParams(1.0f, 1.0f, 0.95f, kind == 0 ? 12.0f : -12.0f, 1.0f, 18000.0f);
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
                    phase += 2.0 * kPiD * 110.0 / kSr;
                }
                l[i] = r[i] = v;
            }
            sh.process(l.data(), r.data(), block);
            for (int i = 0; i < block; ++i)
            {
                finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
                peak = std::max({ peak, std::fabs(l[i]), std::fabs(r[i]) });
            }
        }
        INFO("kind " << kind << " peak " << peak);
        REQUIRE(finite);
        REQUIRE(peak < 4.0f);
    }
}

TEST_CASE("shimmer amount 0 and mix 0 equals pure reverb")
{
    const int n = 20000;
    std::vector<float> l(n), r(n);
    uint32_t s = 6;
    for (int i = 0; i < n; ++i)
    {
        l[i] = 0.5f * noise(s);
        r[i] = 0.5f * noise(s);
    }
    // SpaceBlock mit stummem Shimmer-Zweig
    std::vector<float> sl(l), sr(r);
    dd::SpaceBlock sb;
    sb.prepare(kSr, 12u);
    sb.setReverb(0.6f, 2.5f, 0.4f, 0.7f);
    sb.setShimmer(0.0f, 0.0f, 0.9f, 12.0f, 0.8f, 5000.0f);
    sb.process(sl.data(), sr.data(), n);
    // Reiner Reverb-Pfad: dry + FdnReverb-Wet mit gleichem Seed
    std::vector<float> wl(l), wr(r);
    dd::FdnReverb rv;
    rv.prepare(kSr, 12u);
    rv.setParams(0.6f, 2.5f, 0.4f, 0.7f);
    rv.process(wl.data(), wr.data(), n);
    std::vector<float> el(n), er(n);
    for (int i = 0; i < n; ++i)
    {
        el[i] = l[i] + wl[i];
        er[i] = r[i] + wr[i];
    }
    REQUIRE(bitEqual(sl, el));
    REQUIRE(bitEqual(sr, er));

    // ShimmerReverb allein: amount 0, mix 0 liefert exakt Stille.
    dd::ShimmerReverb sh;
    sh.prepare(kSr, 12u);
    sh.setParams(0.0f, 0.0f, 0.9f, 12.0f, 0.8f, 5000.0f);
    std::vector<float> hl(l), hr(r);
    sh.process(hl.data(), hr.data(), n);
    for (int i = 0; i < n; ++i)
    {
        REQUIRE(hl[i] == 0.0f);
        REQUIRE(hr[i] == 0.0f);
    }
}

TEST_CASE("shimmer regeneration does not pump up loud input")
{
    // Ohne Regelung im Rueckweg stieg der RMS bei amount 1 / feedback 0.95 auf das 3,6-fache.
    double plain = 0.0;
    for (float amount : { 0.0f, 1.0f })
        for (float fb : { 0.5f, 0.95f })
        {
            dd::ShimmerReverb sh;
            sh.prepare(kSr, 3u);
            sh.setParams(amount, 1.0f, fb, 12.0f, 1.0f, 18000.0f);
            const int n = 48000 * 10;
            std::vector<float> l(n), r(n);
            uint32_t s = 11;
            for (int i = 0; i < n; ++i)
                l[i] = r[i] = 0.9f * noise(s);
            sh.process(l.data(), r.data(), n);
            double acc = 0.0;
            float peak = 0.0f;
            for (int i = n / 2; i < n; ++i)
            {
                acc += static_cast<double>(l[i]) * l[i];
                peak = std::max(peak, std::fabs(l[i]));
            }
            const double rmsOut = std::sqrt(acc / (n / 2));
            INFO("amount " << amount << " fb " << fb << " rms " << rmsOut << " peak " << peak);
            if (amount == 0.0f && fb == 0.5f)
                plain = rmsOut;
            REQUIRE(plain > 0.1);
            REQUIRE(rmsOut < plain * 1.41); // hoechstens +3 dB
            REQUIRE(peak < 4.0f);
        }
}

TEST_CASE("shimmer adds energy an octave up")
{
    // 300-Hz-Sinus: mit amount 1 entsteht deutlich Energie um 600 Hz, mit amount 0 nicht.
    auto bandRatio = [](float amount) {
        dd::ShimmerReverb sh;
        sh.prepare(kSr, 5u);
        sh.setParams(amount, 1.0f, 0.8f, 12.0f, 0.7f, 12000.0f);
        const int n = 96000;
        std::vector<float> l(n), r(n);
        for (int i = 0; i < n; ++i)
            l[i] = r[i] = 0.15f * static_cast<float>(std::sin(2.0 * kPiD * 300.0 * i / kSr)); // unter der Regelschwelle
        sh.process(l.data(), r.data(), n);
        const std::vector<float> seg(l.end() - 16384, l.end());
        const auto m = ddtest::magnitudeSpectrum(seg, 16384);
        auto band = [&](double lo, double hi) {
            double e = 0.0;
            for (std::size_t k = 0; k < m.size(); ++k)
            {
                const double f = static_cast<double>(k) * kSr / 16384.0;
                if (f >= lo && f <= hi)
                    e += m[k] * m[k];
            }
            return e;
        };
        return band(570.0, 630.0) / band(270.0, 330.0);
    };
    const double off = bandRatio(0.0f);
    const double on = bandRatio(1.0f);
    INFO("off " << off << " on " << on);
    REQUIRE(off < 0.01);
    REQUIRE(on > 0.05);
}

TEST_CASE("shimmer output is bit-identical across chunk sizes and seeds differ")
{
    const auto ref = renderShimmer(9u, 4096, 4096);
    for (int chunk : { 1, 7, 64, 333 })
        REQUIRE(bitEqual(ref, renderShimmer(9u, 4096, chunk)));
    REQUIRE(bitEqual(ref, renderShimmer(9u, 4096, 4096)));
    REQUIRE_FALSE(bitEqual(ref, renderShimmer(10u, 4096, 4096)));
}
