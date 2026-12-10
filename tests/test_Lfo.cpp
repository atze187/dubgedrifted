#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>
#include "engine/Lfo.h"
#include "engine/Sync.h"

using Catch::Matchers::WithinAbs;

namespace {
constexpr double kSr = 48000.0;
constexpr double kTwoPiD = 6.283185307179586;

dd::SyncDivision division(const std::string& name)
{
    for (int i = 0; i < dd::syncDivisionCount(); ++i)
        if (name == dd::syncDivisionName(i))
            return dd::SyncDivision{i};
    FAIL("unknown division " << name);
    return dd::SyncDivision{0};
}

dd::LfoParams plain(dd::LfoShape shape, float rateHz)
{
    dd::LfoParams p{};
    p.shape = shape;
    p.rateHz = rateHz;
    p.tempoSync = false;
    p.division = dd::SyncDivision{0};
    p.depth = 1.0f;
    p.phase = 0.0f;
    p.retrigger = false;
    p.hostLock = false;
    p.rateDrift = 0.0f;
    p.depthDrift = 0.0f;
    p.shapeDrift = 0.0f;
    return p;
}

double frac(double x) { return x - std::floor(x); }

// Phasenabstand auf dem Kreis, 0..0.5
double phaseError(double a, double b)
{
    const double d = frac(a - b);
    return std::min(d, 1.0 - d);
}

// Referenzformen (q = 0..1), so wie in spec 4.2 / Lfo.h dokumentiert.
double refShape(dd::LfoShape s, double q)
{
    switch (s)
    {
    case dd::LfoShape::Sine: return std::sin(kTwoPiD * q);
    case dd::LfoShape::Triangle: return q < 0.25 ? 4.0 * q : (q < 0.75 ? 2.0 - 4.0 * q : 4.0 * q - 4.0);
    case dd::LfoShape::SawUp: return 2.0 * q - 1.0;
    case dd::LfoShape::SawDown: return 1.0 - 2.0 * q;
    case dd::LfoShape::Square: return q < 0.5 ? 1.0 : -1.0;
    default: return 0.0;
    }
}

double correlation(const std::vector<double>& a, const std::vector<double>& b)
{
    const double n = static_cast<double>(a.size());
    double ma = 0.0, mb = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        ma += a[i];
        mb += b[i];
    }
    ma /= n;
    mb /= n;
    double cov = 0.0, va = 0.0, vb = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        cov += (a[i] - ma) * (b[i] - mb);
        va += (a[i] - ma) * (a[i] - ma);
        vb += (b[i] - mb) * (b[i] - mb);
    }
    return cov / std::sqrt(va * vb);
}

const dd::HostTime kNoHost{false, 0.0, 0.0, 0.0};
} // namespace

TEST_CASE("sine completes one cycle in 1/rate seconds")
{
    for (float rate : {0.7f, 2.0f, 13.0f})
    {
        INFO("rate " << rate);
        dd::Lfo lfo;
        lfo.prepare(kSr, 1);
        lfo.setParams(plain(dd::LfoShape::Sine, rate));
        // Abstand zweier aufsteigender Nulldurchgaenge messen (linear interpoliert).
        std::vector<double> crossings;
        float prev = lfo.process(kNoHost);
        for (int n = 1; n < static_cast<int>(kSr * 4.0 / rate) && crossings.size() < 3; ++n)
        {
            const float v = lfo.process(kNoHost);
            if (prev < 0.0f && v >= 0.0f)
                crossings.push_back(n - 1 + prev / (prev - v));
            prev = v;
        }
        REQUIRE(crossings.size() >= 2);
        const double period = (crossings[1] - crossings[0]) / kSr;
        REQUIRE_THAT(period, WithinAbs(1.0 / rate, 0.005 / rate));
    }
}

TEST_CASE("host lock follows ppq position")
{
    dd::Lfo lfo;
    lfo.prepare(kSr, 11);
    auto p = plain(dd::LfoShape::Sine, 1.0f);
    p.tempoSync = true;
    p.division = division("1/4"); // ein Zyklus pro Viertel
    p.hostLock = true;
    lfo.setParams(p);

    const double bpm = 120.0;
    const double ppqPerSample = bpm / 60.0 / kSr;
    double ppq = 10.25;

    // Erster Aufruf nach prepare rastet sofort ein.
    float prev = lfo.process({true, bpm, ppq, 0.0});
    REQUIRE(phaseError(lfo.phase(), frac(ppq)) < 1e-9);

    float maxStep = 0.0f;
    for (int n = 0; n < 48000; ++n)
    {
        ppq += ppqPerSample;
        const float v = lfo.process({true, bpm, ppq, 0.0});
        maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
    }
    REQUIRE(phaseError(lfo.phase(), frac(ppq)) < 1e-6);

    for (double jump : {0.37, -3.6, 0.5})
    {
        INFO("jump " << jump);
        ppq += jump;
        float v = lfo.process({true, bpm, ppq, 0.0});
        maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
        // gleitet, springt nicht
        REQUIRE(phaseError(lfo.phase(), frac(ppq)) > 0.3);
        for (int n = 0; n < 24000; ++n) // 500 ms
        {
            ppq += ppqPerSample;
            v = lfo.process({true, bpm, ppq, 0.0});
            maxStep = std::max(maxStep, std::abs(v - prev));
            prev = v;
        }
        REQUIRE(phaseError(lfo.phase(), frac(ppq)) < 1e-3);
    }
    REQUIRE(maxStep <= 0.05f);
}

TEST_CASE("host lock without sync follows host seconds")
{
    dd::Lfo lfo;
    lfo.prepare(kSr, 12);
    auto p = plain(dd::LfoShape::Sine, 0.5f);
    p.hostLock = true;
    lfo.setParams(p);

    double sec = 7.3;
    float prev = lfo.process({true, 120.0, 0.0, sec});
    float maxStep = 0.0f;
    for (int n = 0; n < 48000; ++n)
    {
        sec += 1.0 / kSr;
        if (n == 10000)
            sec += 0.9; // Transportsprung
        const float v = lfo.process({true, 120.0, 0.0, sec});
        maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
    }
    REQUIRE(maxStep <= 0.05f);
    REQUIRE(phaseError(lfo.phase(), frac(sec * 0.5)) < 1e-4);
}

TEST_CASE("host lock without sync keeps its rate when rateHz changes")
{
    // Rate als Modulationsziel: alle 16 Samples neu gesetzt, Rampe 0,5 -> 1,0 Hz ueber 10 s bei 300 s Songposition.
    dd::Lfo lfo;
    lfo.prepare(kSr, 14);
    auto p = plain(dd::LfoShape::Sine, 0.5f);
    p.hostLock = true;
    lfo.setParams(p);

    double sec = 300.0;
    lfo.process({true, 120.0, 0.0, sec});
    for (int n = 0; n < 48000; ++n) // 1 s einrasten bei 0,5 Hz
    {
        sec += 1.0 / kSr;
        lfo.process({true, 120.0, 0.0, sec});
    }

    constexpr int rampSamples = 480000;
    double prevPhase = lfo.phase();
    double maxRelErr = 0.0, maxFreq = 0.0;
    for (int n = 0; n < rampSamples; ++n)
    {
        if (n % 16 == 0)
        {
            p.rateHz = 0.5f + 0.5f * static_cast<float>(n) / rampSamples;
            lfo.setParams(p);
        }
        sec += 1.0 / kSr;
        lfo.process({true, 120.0, 0.0, sec});
        const double freq = frac(lfo.phase() - prevPhase) * kSr; // momentane Frequenz aus dem Phaseninkrement
        prevPhase = lfo.phase();
        maxFreq = std::max(maxFreq, freq);
        maxRelErr = std::max(maxRelErr, std::abs(freq - p.rateHz) / p.rateHz);
    }
    REQUIRE(maxRelErr < 0.01);
    REQUIRE(maxFreq < 2.0);
}

TEST_CASE("host lock without sync glides after transport stop and restart")
{
    dd::Lfo lfo;
    lfo.prepare(kSr, 15);
    auto p = plain(dd::LfoShape::Sine, 3.0f);
    p.hostLock = true;
    lfo.setParams(p);

    double sec = 42.0;
    float prev = lfo.process({true, 120.0, 0.0, sec});
    float maxStep = 0.0f;
    for (int n = 0; n < 4 * 48000; ++n)
    {
        const bool running = n < 48000 || n >= 96000; // 1 s Stopp in der Mitte
        if (running)
            sec += 1.0 / kSr;
        if (n == 144000)
            sec -= 20.0; // Ruecksprung (Loop)
        const float v = lfo.process({true, 120.0, 0.0, sec});
        REQUIRE(std::isfinite(v));
        maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
    }
    REQUIRE(maxStep <= 0.05f);
    // 1 s Stopp verschiebt das Ziel nicht; nach dem Ruecksprung folgt die Phase der integrierten Zeit.
    REQUIRE(phaseError(lfo.phase(), frac(sec * 3.0)) < 1e-4);
}

TEST_CASE("invalid host time falls back to free running")
{
    for (bool sync : {false, true})
    {
        INFO("sync " << sync);
        dd::Lfo lfo;
        lfo.prepare(kSr, 3);
        auto p = plain(dd::LfoShape::Sine, 2.0f);
        p.tempoSync = sync;
        p.division = division("1/4"); // 2 Hz bei Standardtempo 120 bpm
        p.hostLock = true;
        lfo.setParams(p);

        float prev = lfo.process(dd::HostTime{false});
        float maxStep = 0.0f;
        int crossings = 0;
        for (int n = 1; n < 96000; ++n) // 2 s frei
        {
            const float v = lfo.process(dd::HostTime{false});
            REQUIRE(std::isfinite(v));
            if (prev < 0.0f && v >= 0.0f)
                ++crossings;
            maxStep = std::max(maxStep, std::abs(v - prev));
            prev = v;
        }
        REQUIRE(crossings >= 3);
        REQUIRE(crossings <= 4);
        REQUIRE(maxStep <= static_cast<float>(kTwoPiD * 2.0 / kSr) * 1.01f + 1e-6f);

        // gueltig -> ungueltig -> gueltig: immer stetig
        double ppq = 5.6;
        for (int n = 0; n < 144000; ++n)
        {
            ppq += 2.0 / kSr;
            const bool valid = n < 48000 || n >= 96000;
            const float v = lfo.process({valid, 120.0, ppq, ppq * 0.5});
            REQUIRE(std::isfinite(v));
            maxStep = std::max(maxStep, std::abs(v - prev));
            prev = v;
        }
        REQUIRE(maxStep <= 0.05f);
    }
}

TEST_CASE("bpm zero does not produce nan")
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const dd::HostTime cases[] = {
        {true, 0.0, 3.3, 1.0}, {true, -20.0, 3.3, 1.0}, {true, nan, 3.3, 1.0},
        {true, 120.0, nan, nan}, {true, inf, inf, inf}, {false, 0.0, 0.0, 0.0}};
    for (bool lock : {false, true})
        for (const auto& h : cases)
        {
            INFO("lock " << lock << " bpm " << h.bpm << " ppq " << h.ppqPosition);
            dd::Lfo lfo;
            lfo.prepare(kSr, 4);
            auto p = plain(dd::LfoShape::Sine, 2.0f);
            p.tempoSync = true;
            p.division = division("1/4");
            p.hostLock = lock;
            p.rateDrift = 1.0f;
            lfo.setParams(p);
            float lo = 1.0f, hi = -1.0f, prev = 0.0f, maxStep = 0.0f;
            for (int n = 0; n < 48000; ++n)
            {
                const float v = lfo.process(h);
                REQUIRE(std::isfinite(v));
                REQUIRE(std::abs(v) <= 1.0f);
                if (n > 0)
                    maxStep = std::max(maxStep, std::abs(v - prev));
                prev = v;
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            // laeuft frei weiter (Standardtempo), statt stehen zu bleiben
            REQUIRE(lo < -0.9f);
            REQUIRE(hi > 0.9f);
            REQUIRE(maxStep <= 0.05f);
        }
}

TEST_CASE("retrigger resets phase on request, free LFO does not")
{
    auto p = plain(dd::LfoShape::Sine, 3.0f);
    p.phase = 0.1f;

    SECTION("retrigger on")
    {
        p.retrigger = true;
        dd::Lfo lfo;
        lfo.prepare(kSr, 5);
        lfo.setParams(p);
        const float first = lfo.process(kNoHost);
        REQUIRE_THAT(first, WithinAbs(std::sin(kTwoPiD * 0.1), 1e-6));
        for (int n = 0; n < 1000; ++n)
            lfo.process(kNoHost);
        lfo.retrigger();
        REQUIRE(lfo.process(kNoHost) == first);
        REQUIRE(lfo.phase() == 0.0);
    }

    SECTION("retrigger off: free LFO never resets")
    {
        p.retrigger = false;
        dd::Lfo a, b;
        a.prepare(kSr, 5);
        b.prepare(kSr, 5);
        a.setParams(p);
        b.setParams(p);
        for (int n = 0; n < 48000; ++n)
        {
            if (n % 997 == 500)
                a.retrigger();
            REQUIRE(a.process(kNoHost) == b.process(kNoHost));
        }
    }
}

TEST_CASE("relative randomness zero equals plain shape")
{
    const dd::LfoShape shapes[] = {dd::LfoShape::Sine, dd::LfoShape::Triangle, dd::LfoShape::SawUp,
                                   dd::LfoShape::SawDown, dd::LfoShape::Square};
    for (auto s : shapes)
    {
        INFO("shape " << static_cast<int>(s));
        dd::Lfo lfo;
        lfo.prepare(kSr, 6);
        auto p = plain(s, 1.3f);
        p.depth = 0.7f;
        p.phase = 0.2f;
        lfo.setParams(p);
        double maxErr = 0.0;
        for (int n = 0; n < 96000; ++n)
        {
            // Parameter sind float: Referenz mit denselben Werten rechnen
            const double q = frac(n * static_cast<double>(1.3f) / kSr + static_cast<double>(0.2f));
            const float v = lfo.process(kNoHost);
            maxErr = std::max(maxErr, std::abs(v - 0.7 * refShape(s, q)));
        }
        REQUIRE(maxErr < 1e-5);
    }
}

TEST_CASE("rate drift stays within one octave")
{
    // 10 Minuten simulierte Zeit; niedrige Abtastrate haelt den Test schnell.
    constexpr double sr = 4800.0;
    constexpr int samples = static_cast<int>(sr * 600.0);
    for (float amount : {1.0f, 0.5f})
    {
        INFO("rateDrift " << amount);
        dd::Lfo lfo;
        lfo.prepare(sr, 7);
        auto p = plain(dd::LfoShape::Sine, 2.0f);
        p.rateDrift = amount;
        lfo.setParams(p);
        const float limit = std::exp2(amount);
        float lo = 1e9f, hi = 0.0f;
        bool finite = true;
        for (int n = 0; n < samples; ++n)
        {
            finite = finite && std::isfinite(lfo.process(kNoHost));
            const float r = lfo.effectiveRateHz();
            lo = std::min(lo, r);
            hi = std::max(hi, r);
        }
        REQUIRE(finite);
        REQUIRE(lo >= 2.0f / limit * 0.9999f);
        REQUIRE(hi <= 2.0f * limit * 1.0001f);
        REQUIRE(hi / lo > std::sqrt(limit)); // die Drift bewegt sich wirklich
    }
}

TEST_CASE("depth drift never exceeds the set depth and stays above half of it")
{
    constexpr double sr = 4800.0;
    constexpr int samples = static_cast<int>(sr * 600.0);
    constexpr int period = 2400; // 2 Hz
    dd::Lfo lfo;
    lfo.prepare(sr, 8);
    auto p = plain(dd::LfoShape::Sine, 2.0f);
    p.depth = 0.8f;
    p.depthDrift = 1.0f;
    lfo.setParams(p);
    float cyclePeak = 0.0f, minPeak = 1.0f, minDepth = 1.0f, maxDepth = 0.0f, maxOut = 0.0f;
    for (int n = 0; n < samples; ++n)
    {
        const float v = lfo.process(kNoHost);
        maxOut = std::max(maxOut, std::abs(v));
        const float d = lfo.effectiveDepth();
        minDepth = std::min(minDepth, d);
        maxDepth = std::max(maxDepth, d);
        cyclePeak = std::max(cyclePeak, std::abs(v));
        if ((n + 1) % period == 0)
        {
            minPeak = std::min(minPeak, cyclePeak);
            cyclePeak = 0.0f;
        }
    }
    REQUIRE(maxOut <= 0.8f + 1e-6f);
    REQUIRE(maxDepth <= 0.8f + 1e-6f);
    REQUIRE(minDepth >= 0.4f - 1e-6f);
    REQUIRE(minPeak >= 0.4f * 0.999f);
    REQUIRE(minDepth < 0.6f); // die Drift bewegt sich wirklich
}

TEST_CASE("shape drift keeps the shape recognizable")
{
    constexpr double sr = 4800.0;
    constexpr int period = 1200; // 4 Hz
    constexpr int cycles = 400;

    struct Case
    {
        dd::LfoShape shape;
        dd::LfoShape neighbour;
    };
    const Case cases[] = {{dd::LfoShape::Sine, dd::LfoShape::Triangle},
                          {dd::LfoShape::Triangle, dd::LfoShape::Sine},
                          {dd::LfoShape::Square, dd::LfoShape::Triangle}};
    for (const auto& c : cases)
    {
        INFO("shape " << static_cast<int>(c.shape));
        dd::Lfo lfo;
        lfo.prepare(sr, 9);
        auto p = plain(c.shape, 4.0f);
        p.shapeDrift = 1.0f;
        lfo.setParams(p);
        std::vector<double> out(period), self(period), other(period), square(period);
        for (int i = 0; i < period; ++i)
        {
            const double q = static_cast<double>(i) / period;
            self[i] = refShape(c.shape, q);
            other[i] = refShape(c.neighbour, q);
            square[i] = refShape(dd::LfoShape::Square, q);
        }
        double minSelf = 1.0;
        float prev = 0.0f, maxStep = 0.0f;
        for (int k = 0; k < cycles; ++k)
        {
            for (int i = 0; i < period; ++i)
            {
                const float v = lfo.process(kNoHost);
                if (c.shape != dd::LfoShape::Square && (k > 0 || i > 0))
                    maxStep = std::max(maxStep, std::abs(v - prev));
                prev = v;
                out[i] = v;
            }
            const double rSelf = correlation(out, self);
            const double rOther = correlation(out, other);
            minSelf = std::min(minSelf, rSelf);
            REQUIRE(std::max(std::abs(rSelf), std::abs(rOther)) > 0.9);
            if (c.shape == dd::LfoShape::Sine)
            {
                // Sine wird nie zu Square: naeher an Sine/Triangle als an Square.
                REQUIRE(correlation(out, square) < std::max(rSelf, rOther));
            }
        }
        REQUIRE(minSelf < 0.9999); // die Form morpht wirklich
        if (c.shape != dd::LfoShape::Square)
            REQUIRE(maxStep < 0.01f); // keine Kante
    }

    SECTION("saws skew toward each other but keep their direction")
    {
        for (auto s : {dd::LfoShape::SawUp, dd::LfoShape::SawDown})
        {
            INFO("shape " << static_cast<int>(s));
            dd::Lfo lfo;
            lfo.prepare(sr, 10);
            auto p = plain(s, 4.0f);
            p.shapeDrift = 1.0f;
            lfo.setParams(p);
            std::vector<double> out(period), self(period), opposite(period);
            const auto opp = s == dd::LfoShape::SawUp ? dd::LfoShape::SawDown : dd::LfoShape::SawUp;
            for (int i = 0; i < period; ++i)
            {
                self[i] = refShape(s, static_cast<double>(i) / period);
                opposite[i] = refShape(opp, static_cast<double>(i) / period);
            }
            double minSelf = 1.0;
            for (int k = 0; k < cycles; ++k)
            {
                for (int i = 0; i < period; ++i)
                    out[i] = lfo.process(kNoHost);
                const double rSelf = correlation(out, self);
                minSelf = std::min(minSelf, rSelf);
                REQUIRE(rSelf > 0.55);
                REQUIRE(correlation(out, opposite) < 0.0);
            }
            REQUIRE(minSelf < 0.999);
        }
    }
}

TEST_CASE("random and sample&hold ignore shape drift")
{
    for (auto s : {dd::LfoShape::Random, dd::LfoShape::SampleHold})
    {
        INFO("shape " << static_cast<int>(s));
        dd::Lfo a, b;
        a.prepare(kSr, 13);
        b.prepare(kSr, 13);
        auto p = plain(s, 5.0f);
        p.rateDrift = 0.5f;
        p.depthDrift = 0.5f;
        a.setParams(p);
        p.shapeDrift = 1.0f;
        b.setParams(p);
        float lo = 1.0f, hi = -1.0f;
        int mismatches = 0;
        for (int n = 0; n < 480000; ++n)
        {
            const float v = a.process(kNoHost);
            if (v != b.process(kNoHost))
                ++mismatches;
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        REQUIRE(mismatches == 0);
        REQUIRE(hi - lo > 0.5f); // erzeugt tatsaechlich Zufallswerte
    }
}

TEST_CASE("equal seed gives equal output, different seed differs")
{
    for (auto s : {dd::LfoShape::Sine, dd::LfoShape::SampleHold, dd::LfoShape::Random})
    {
        INFO("shape " << static_cast<int>(s));
        auto p = plain(s, 3.0f);
        p.rateDrift = 1.0f;
        p.depthDrift = 1.0f;
        p.shapeDrift = 1.0f;
        dd::Lfo a, b, c;
        a.prepare(kSr, 42);
        b.prepare(kSr, 42);
        c.prepare(kSr, 43);
        a.setParams(p);
        b.setParams(p);
        c.setParams(p);
        bool differs = false;
        int mismatches = 0;
        std::vector<float> first;
        first.reserve(48000);
        for (int n = 0; n < 480000; ++n)
        {
            const float va = a.process(kNoHost);
            if (n < 48000)
                first.push_back(va);
            if (va != b.process(kNoHost))
                ++mismatches;
            if (va != c.process(kNoHost))
                differs = true;
        }
        REQUIRE(mismatches == 0);
        REQUIRE(differs);

        // erneutes prepare startet bit-identisch neu
        a.prepare(kSr, 42);
        for (int n = 0; n < 48000; ++n)
            if (a.process(kNoHost) != first[static_cast<std::size_t>(n)])
                ++mismatches;
        REQUIRE(mismatches == 0);
    }
}
