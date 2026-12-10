#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <vector>
#include "TestUtil.h"
#include "engine/fx/FilterBlock.h"

namespace {

constexpr double kSr = 48000.0;
constexpr double kPiD = 3.14159265358979323846;

// Sinus durch den Filter, RMS nach dem Einschwingen im Verhältnis zum Eingang.
double gainAt(float freq, float cutoff, float res, float type)
{
    dd::FilterBlock f;
    f.prepare(kSr);
    f.setParams(cutoff, res, type, 0.0f, 1.0f);
    const int n = 48000;
    std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i)
        l[i] = r[i] = 0.5f * static_cast<float>(std::sin(2.0 * kPiD * freq * i / kSr));
    f.process(l.data(), r.data(), n);
    std::vector<float> tail(l.begin() + 24000, l.end());
    return ddtest::rms(tail) / (0.5 / std::sqrt(2.0));
}

double toDb(double g) { return 20.0 * std::log10(g + 1e-12); }

} // namespace

TEST_CASE("lowpass attenuates 10 kHz by at least 20 dB at 1 kHz cutoff")
{
    CHECK(toDb(gainAt(10000.0f, 1000.0f, 0.0f, 0.0f)) < -20.0);
    CHECK(toDb(gainAt(100.0f, 1000.0f, 0.0f, 0.0f)) > -1.0);
}

TEST_CASE("highpass attenuates 100 Hz by at least 20 dB at 1 kHz cutoff")
{
    CHECK(toDb(gainAt(100.0f, 1000.0f, 0.0f, 2.0f / 3.0f)) < -20.0);
    CHECK(toDb(gainAt(10000.0f, 1000.0f, 0.0f, 2.0f / 3.0f)) > -1.0);
}

TEST_CASE("notch removes the cutoff frequency by at least 30 dB")
{
    CHECK(toDb(gainAt(1000.0f, 1000.0f, 0.0f, 1.0f)) < -30.0);
    CHECK(toDb(gainAt(100.0f, 1000.0f, 0.0f, 1.0f)) > -1.0);
    CHECK(toDb(gainAt(10000.0f, 1000.0f, 0.0f, 1.0f)) > -1.0);
}

TEST_CASE("bandpass has peak gain 1 at cutoff")
{
    const double g = gainAt(1000.0f, 1000.0f, 0.5f, 1.0f / 3.0f);
    CHECK(g == Catch::Approx(1.0).margin(0.02));
    CHECK(gainAt(100.0f, 1000.0f, 0.5f, 1.0f / 3.0f) < 0.5);
}

TEST_CASE("mix 0 is bit-identical to the input")
{
    dd::FilterBlock f;
    f.prepare(kSr);
    f.setParams(500.0f, 0.7f, 0.4f, 0.8f, 0.0f);
    const int n = 1024;
    std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i)
    {
        l[i] = 0.7f * static_cast<float>(std::sin(0.05 * i));
        r[i] = 0.3f * static_cast<float>(std::cos(0.11 * i));
    }
    const auto l0 = l;
    const auto r0 = r;
    for (int i = 0; i < n; i += 16)
    {
        f.setParams(500.0f, 0.7f, 0.4f, 0.8f, 0.0f);
        f.process(l.data() + i, r.data() + i, 16);
    }
    CHECK(std::memcmp(l.data(), l0.data(), n * sizeof(float)) == 0);
    CHECK(std::memcmp(r.data(), r0.data(), n * sizeof(float)) == 0);
}

TEST_CASE("drive adds harmonics only above 0")
{
    auto harmonic3 = [](float drive) {
        dd::FilterBlock f;
        f.prepare(kSr);
        f.setParams(20000.0f, 0.0f, 0.0f, drive, 1.0f);
        const int n = 8192;
        std::vector<float> l(n), r(n);
        // 3000 Hz auf ganzzahliger Bin-Lage (Bin 512 bei 8192 Punkten und 48 kHz = 3000 Hz): 1000 Hz = Bin 170.67,
        // daher 1500 Hz (Bin 256) mit dritter Harmonischer 4500 Hz (Bin 768).
        for (int i = 0; i < n; ++i)
            l[i] = r[i] = 0.5f * static_cast<float>(std::sin(2.0 * kPiD * 256.0 * i / n));
        f.process(l.data(), r.data(), n);
        const auto m = ddtest::magnitudeSpectrum(l, n);
        return m[768] / m[256];
    };
    CHECK(harmonic3(0.0f) < 1e-4);
    CHECK(harmonic3(0.5f) > 1e-3);
    CHECK(harmonic3(1.0f) > harmonic3(0.5f));
}

TEST_CASE("resonance max does not blow up")
{
    for (float type : { 0.0f, 1.0f / 3.0f, 2.0f / 3.0f, 1.0f })
    {
        dd::FilterBlock f;
        f.prepare(kSr);
        f.setParams(1000.0f, 1.0f, type, 0.0f, 1.0f);
        std::vector<float> l(48000, 0.0f), r(48000, 0.0f);
        l[0] = r[0] = 1.0f;
        f.process(l.data(), r.data(), 48000);
        float peak = 0.0f;
        for (float v : l)
        {
            REQUIRE(std::isfinite(v));
            peak = std::max(peak, std::abs(v));
        }
        CHECK(peak < 100.0f);
        CHECK(std::abs(l.back()) < 100.0f);
    }
}

TEST_CASE("cutoff sweep produces no discontinuity above -60 dBFS")
{
    dd::FilterBlock f;
    f.prepare(kSr);
    const int n = 96000;
    std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i)
        l[i] = r[i] = 0.5f * static_cast<float>(std::sin(2.0 * kPiD * 100.0 * i / kSr));
    for (int i = 0; i < n; i += 16)
    {
        const float t = static_cast<float>(i) / n;
        f.setParams(200.0f * std::pow(40.0f, t), 0.3f, 0.0f, 0.0f, 1.0f);
        f.process(l.data() + i, r.data() + i, 16);
    }
    double worst = 0.0;
    for (int i = 2; i < n; ++i)
        worst = std::max(worst, std::abs(static_cast<double>(l[i]) - 2.0 * l[i - 1] + l[i - 2]));
    CHECK(worst < 0.001); // -60 dBFS
}

TEST_CASE("output does not depend on block size")
{
    const int n = 4096;
    std::vector<float> inL(n), inR(n);
    for (int i = 0; i < n; ++i)
    {
        inL[i] = 0.6f * static_cast<float>(std::sin(0.031 * i) + 0.3 * std::sin(0.77 * i));
        inR[i] = 0.5f * static_cast<float>(std::cos(0.043 * i));
    }
    auto run = [&](int chunk) {
        dd::FilterBlock f;
        f.prepare(kSr);
        auto l = inL;
        auto r = inR;
        // setParams im festen 16er-Raster; process in beliebigen Stücken dazwischen.
        int pos = 0;
        while (pos < n)
        {
            const int blockEnd = std::min(n, pos + chunk);
            int p = pos;
            while (p < blockEnd)
            {
                if (p % 16 == 0)
                {
                    const float t = static_cast<float>(p / 16 % 7) / 7.0f;
                    f.setParams(300.0f + 5000.0f * t, 0.2f + 0.7f * t, 0.15f + 0.7f * t, 0.6f * t, 0.5f + 0.5f * t);
                }
                const int next = std::min(blockEnd, (p / 16 + 1) * 16);
                f.process(l.data() + p, r.data() + p, next - p);
                p = next;
            }
            pos = blockEnd;
        }
        return std::make_pair(l, r);
    };
    const auto ref = run(n);
    for (int chunk : { 1, 7, 64, 333 })
    {
        const auto got = run(chunk);
        CHECK(std::memcmp(got.first.data(), ref.first.data(), n * sizeof(float)) == 0);
        CHECK(std::memcmp(got.second.data(), ref.second.data(), n * sizeof(float)) == 0);
    }
}

TEST_CASE("non-finite parameters keep previous values")
{
    dd::FilterBlock f;
    f.prepare(kSr);
    f.setParams(1000.0f, 0.5f, 0.0f, 0.0f, 1.0f);
    f.setParams(std::nanf(""), INFINITY, std::nanf(""), std::nanf(""), std::nanf(""));
    std::vector<float> l(256, 0.5f), r(256, 0.5f);
    f.process(l.data(), r.data(), 256);
    for (float v : l)
        REQUIRE(std::isfinite(v));
}
