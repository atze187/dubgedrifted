#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <vector>
#include "engine/Mixer.h"
#include "engine/Oscillator.h"
#include "tests/TestUtil.h"

using dd::Waveform;

namespace {
std::vector<dd::Stereo> run(dd::Oscillator& o, Waveform w, float shape, float f, int n)
{
    std::vector<dd::Stereo> v(static_cast<std::size_t>(n));
    for (auto& s : v)
        s = o.process(w, shape, f);
    return v;
}
bool same(const std::vector<dd::Stereo>& a, const std::vector<dd::Stereo>& b)
{
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].l != b[i].l || a[i].r != b[i].r)
            return false;
    return true;
}
} // namespace

TEST_CASE("oscillator is deterministic for equal seed")
{
    dd::Oscillator a, b, c;
    a.prepare(48000.0, 42);
    b.prepare(48000.0, 42);
    c.prepare(48000.0, 43);
    const auto va = run(a, Waveform::Noise, 0.7f, 100.0f, 4096);
    const auto vb = run(b, Waveform::Noise, 0.7f, 100.0f, 4096);
    const auto vc = run(c, Waveform::Noise, 0.7f, 100.0f, 4096);
    REQUIRE(same(va, vb));
    REQUIRE_FALSE(same(va, vc));
}

TEST_CASE("noise colour: dark has less high frequency energy")
{
    dd::Oscillator a, b;
    a.prepare(48000.0, 1);
    b.prepare(48000.0, 1);
    std::vector<float> dark, bright;
    for (int i = 0; i < 8192; ++i)
    {
        dark.push_back(a.process(Waveform::Noise, 0.0f, 100.0f).l);
        bright.push_back(b.process(Waveform::Noise, 1.0f, 100.0f).l);
    }
    const auto md = ddtest::magnitudeSpectrum(dark, 8192);
    const auto mb = ddtest::magnitudeSpectrum(bright, 8192);
    double hd = 0.0, hb = 0.0;
    for (std::size_t i = 2048; i < 4096; ++i)
    {
        hd += md[i] * md[i];
        hb += mb[i] * mb[i];
    }
    REQUIRE(hd < hb * 0.01);
}

TEST_CASE("phase offset is limited to 120 degrees")
{
    dd::Oscillator a, b;
    a.prepare(48000.0, 1);
    b.prepare(48000.0, 1);
    a.setPhaseOffset(6.0f);
    b.setPhaseOffset(2.094f);
    REQUIRE(same(run(a, Waveform::Sine, 0.0f, 440.0f, 512), run(b, Waveform::Sine, 0.0f, 440.0f, 512)));
}

TEST_CASE("phase offset shifts only the right channel")
{
    dd::Oscillator a, b;
    a.prepare(48000.0, 1);
    b.prepare(48000.0, 1);
    a.setPhaseOffset(1.0f);
    const auto va = run(a, Waveform::Sine, 0.0f, 440.0f, 256);
    const auto vb = run(b, Waveform::Sine, 0.0f, 440.0f, 256);
    bool rightDiffers = false;
    for (std::size_t i = 0; i < va.size(); ++i)
    {
        REQUIRE(va[i].l == vb[i].l);
        rightDiffers = rightDiffers || va[i].r != vb[i].r;
    }
    REQUIRE(rightDiffers);
}

TEST_CASE("saw has no energy above nyquist alias floor")
{
    constexpr std::size_t n = 16384;
    constexpr double sr = 48000.0, f0 = 5000.0;
    dd::Oscillator o;
    o.prepare(sr, 1);
    std::vector<float> x;
    for (std::size_t i = 0; i < n; ++i)
        x.push_back(o.process(Waveform::Saw, 2.0f / 3.0f, static_cast<float>(f0)).l);
    const auto m = ddtest::magnitudeSpectrum(x, n);
    const double binHz = sr / static_cast<double>(n);
    const std::size_t fund = static_cast<std::size_t>(std::lround(f0 / binHz));
    const double fundMag = m[fund];
    double worst = 0.0;
    for (std::size_t i = 4; i < m.size() - 1; ++i)
    {
        const double hz = static_cast<double>(i) * binHz;
        const double nearest = std::round(hz / f0) * f0;
        if (std::abs(hz - nearest) < 12.0 * binHz)
            continue; // true harmonic (Hann main lobe and leakage)
        worst = std::max(worst, m[i]);
    }
    const double db = 20.0 * std::log10(worst / fundMag);
    INFO("worst alias relative to fundamental: " << db << " dB");
    REQUIRE(db < -40.0);
}

TEST_CASE("shape sweep is continuous")
{
    for (Waveform w : {Waveform::Sine, Waveform::Saw})
    {
        for (float s : {0.0f, 0.2f, 0.3333f, 0.5f, 0.6666f, 0.9f})
        {
            dd::Oscillator a, b;
            a.prepare(48000.0, 1);
            b.prepare(48000.0, 1);
            std::vector<float> xa, xb;
            for (int i = 0; i < 2048; ++i)
            {
                xa.push_back(a.process(w, s, 220.0f).l);
                xb.push_back(b.process(w, s + 0.001f, 220.0f).l);
            }
            std::vector<float> d(xa.size());
            for (std::size_t i = 0; i < d.size(); ++i)
                d[i] = xa[i] - xb[i];
            INFO("shape " << s);
            REQUIRE(ddtest::rms(d) < 0.01);
        }
    }
}

TEST_CASE("mixer: mute, level and equal-power pan")
{
    std::array<dd::Stereo, 4> in{};
    for (auto& s : in)
        s = {1.0f, 1.0f};
    std::array<dd::MixerChannel, 4> ch{};
    for (auto& c : ch)
        c.mute = true;
    ch[0] = {1.0f, -1.0f, false};
    auto out = dd::mixChannels(in, ch);
    REQUIRE(std::abs(out.l - 1.0f) < 1e-5f);
    REQUIRE(std::abs(out.r) < 1e-5f);
    ch[0] = {0.5f, 0.0f, false};
    out = dd::mixChannels(in, ch);
    REQUIRE(std::abs(out.l - out.r) < 1e-5f);
    REQUIRE(std::abs(out.l * out.l + out.r * out.r - 0.25f) < 1e-4f);
}
