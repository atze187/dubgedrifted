#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>
#include "engine/Engine.h"
#include "engine/EngineParams.h"
#include "engine/ModMatrix.h"
#include "engine/Rng.h"
#include "tests/TestUtil.h"

namespace {

using dd::Engine;
using dd::EngineParams;
using dd::Source;
using dd::Target;

constexpr double kSr = 48000.0;
constexpr double kBpm = 120.0;

struct Event
{
    enum Kind { On, Off, AllOff, Cc, Bend, Touch };
    std::int64_t at;
    Kind kind;
    int a;
    float v;
};

struct Stereo
{
    std::vector<float> l, r;
};

dd::HostTime hostAt(std::int64_t sample, double sr = kSr, double bpm = kBpm)
{
    dd::HostTime h;
    h.valid = true;
    h.bpm = bpm;
    h.seconds = static_cast<double>(sample) / sr;
    h.ppqPosition = static_cast<double>(sample) / sr * bpm / 60.0;
    return h;
}

void apply(Engine& e, const Event& ev)
{
    switch (ev.kind)
    {
    case Event::On: e.noteOn(ev.a, ev.v); break;
    case Event::Off: e.noteOff(ev.a, ev.v); break;
    case Event::AllOff: e.allNotesOff(); break;
    case Event::Cc: e.controlChange(ev.a, ev.v); break;
    case Event::Bend: e.pitchBend(ev.v); break;
    case Event::Touch: e.aftertouch(ev.v); break;
    }
}

// Rendert total Samples ab Sample 'start' in Blöcken der Größe block; Blöcke werden wie bei einem Host
// an Ereignissen geteilt. Ereignisse (sortiert, Zeit absolut) wirken vor dem Sample, an dem sie liegen.
Stereo render(Engine& e, std::int64_t start, int total, int block, const std::vector<Event>& events = {},
              bool host = true, double sr = kSr)
{
    Stereo out;
    out.l.assign(static_cast<std::size_t>(total), 0.0f);
    out.r.assign(static_cast<std::size_t>(total), 0.0f);
    std::size_t next = 0;
    while (next < events.size() && events[next].at < start)
        ++next;
    int done = 0;
    while (done < total)
    {
        const std::int64_t now = start + done;
        while (next < events.size() && events[next].at <= now)
            apply(e, events[next++]);
        int n = std::min(block, total - done);
        if (next < events.size())
            n = static_cast<int>(std::min<std::int64_t>(n, events[next].at - now));
        dd::HostTime h = host ? hostAt(now, sr) : dd::HostTime {};
        e.process(out.l.data() + done, out.r.data() + done, n, h);
        done += n;
    }
    return out;
}

std::vector<float> slice(const std::vector<float>& v, std::size_t from, std::size_t len)
{
    return std::vector<float>(v.begin() + static_cast<std::ptrdiff_t>(from),
                              v.begin() + static_cast<std::ptrdiff_t>(from + len));
}

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-30)); }

// Frequenz aus aufsteigenden Nulldurchgängen (linear interpoliert).
double estimateFreq(const std::vector<float>& x, double sr = kSr)
{
    double first = -1.0, last = -1.0;
    int count = 0;
    for (std::size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = static_cast<double>(i - 1) + static_cast<double>(-x[i - 1]) / static_cast<double>(x[i] - x[i - 1]);
            if (first < 0.0)
                first = t;
            last = t;
            ++count;
        }
    if (count < 2)
        return 0.0;
    return static_cast<double>(count - 1) * sr / (last - first);
}

bool bitEqual(const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

bool allFinite(const std::vector<float>& v)
{
    return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); });
}

// true, wenn die Umgebungsvariable DD_CPU_BUDGET genau "1" ist.
[[maybe_unused]] bool cpuBudgetEnabled()
{
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&value, &len, "DD_CPU_BUDGET") != 0 || value == nullptr)
        return false;
    const bool on = std::strcmp(value, "1") == 0;
    std::free(value);
    return on;
#else
    const char* value = std::getenv("DD_CPU_BUDGET");
    return value != nullptr && std::strcmp(value, "1") == 0;
#endif
}

// Ein Oszillator (osc 0) hörbar, die übrigen stumm; alle Effekte umgangen.
EngineParams singleOsc(dd::OscMode mode, dd::Waveform wave)
{
    EngineParams p;
    for (auto& o : p.osc)
        o.level = 0.0f;
    p.osc[0].mode = mode;
    p.osc[0].wave = wave;
    p.osc[0].level = 0.5f;
    p.bypass = {true, true, true, true};
    return p;
}

dd::ModSlot slot(Source s, Target t, float amount)
{
    dd::ModSlot m;
    m.on = true;
    m.source = s;
    m.target = t;
    m.amount = amount;
    return m;
}

// Gemischte Einstellung mit Noten, Matrix und Host Lock für die Determinismus-Tests.
EngineParams richParams(std::uint32_t seed)
{
    EngineParams p;
    p.seed = seed;
    p.osc[0] = {dd::Waveform::Saw, 0.0f, dd::OscMode::Auto, 0.0f, 0.0f, 0.3f, -0.3f, false, 0.5f};
    p.osc[1] = {dd::Waveform::Square, -0.2f, dd::OscMode::Midi, 0.0f, 5.0f, 0.4f, 0.4f, false, 0.2f};
    p.osc[2] = {dd::Waveform::Sine, 0.1f, dd::OscMode::Both, 7.0f, 0.0f, 0.3f, 0.0f, false, 1.0f};
    p.osc[3] = {dd::Waveform::Noise, -0.5f, dd::OscMode::Midi, 12.0f, -3.0f, 0.2f, 0.2f, false, 0.0f};
    p.env = {0.01f, 0.02f, 0.1f, 0.6f, 0.2f};
    p.lfo[0].rateHz = 3.0f;
    p.lfo[0].tempoSync = true;
    p.lfo[0].division = dd::SyncDivision {6}; // 1/8
    p.lfo[0].hostLock = true;
    p.lfo[1].shape = dd::LfoShape::Random;
    p.lfo[1].rateHz = 0.7f;
    p.lfo[1].hostLock = true;
    p.lfo[1].rateDrift = 0.5f;
    p.lfo[1].shapeDrift = 0.5f;
    p.lfo[2].shape = dd::LfoShape::Triangle;
    p.lfo[2].rateHz = 5.0f;
    p.lfo[2].depthDrift = 0.7f;
    p.lfo[2].retrigger = true;
    p.drift[0].rateHz = 2.0f;
    p.drift[1].rateHz = 0.5f;
    p.random[0].rateHz = 6.0f;
    p.random[1].slew = true;
    p.random[1].tempoSync = true;
    p.random[1].noteTrigger = true;
    p.filter = {1500.0f, 0.4f, 0.1f, 0.2f, 1.0f};
    p.texture = {0.4f, 600.0f, 0.3f, 12.0f, 2.0f, 0.2f, 1.0f};
    p.delay = {0.3f, true, dd::SyncDivision {9}, 0.5f, 0.6f, 0.3f, 0.3f};
    p.reverb = {0.6f, 2.0f, 0.4f, 0.3f};
    p.shimmer = {0.5f, 0.2f, 0.5f, 12.0f, 0.6f, 5000.0f};
    p.ccAssign[0] = 74;
    p.slots[0] = slot(Source::Lfo1, Target::FilterCutoff, 0.4f);
    p.slots[1] = slot(Source::Drift1, Target::Osc1Pitch, 0.02f);
    p.slots[2] = slot(Source::Random1, Target::Osc2Pan, 0.5f);
    p.slots[3] = slot(Source::Lfo2, Target::DelayTime, 0.1f);
    p.slots[3].amountMod = Source::ModWheel;
    p.slots[4] = slot(Source::Envelope, Target::Osc4Level, 0.3f);
    p.slots[5] = slot(Source::Drift2, Target::Lfo1Depth, -0.5f);
    p.slots[6] = slot(Source::Lfo3, Target::Drift1Rate, 0.5f);
    p.slots[7] = slot(Source::Cc1, Target::Osc3StereoWidth, 0.5f);
    p.slots[8] = slot(Source::Note, Target::TextureResonatorFrequency, 0.5f);
    p.slots[9] = slot(Source::PitchBend, Target::Osc2Pitch, 0.1f);
    p.slots[10] = slot(Source::Lfo4, Target::Osc1WaveShape, 0.3f);
    p.slots[11] = slot(Source::Random2, Target::ReverbMix, 0.2f);
    return p;
}

std::vector<Event> richEvents()
{
    return {
        {1000, Event::On, 60, 0.8f},   {2333, Event::Cc, 1, 0.7f},    {5001, Event::On, 64, 0.5f},
        {7777, Event::Cc, 74, 0.3f},   {9001, Event::On, 67, 0.9f},   {11113, Event::Bend, 0, 0.4f},
        {15000, Event::On, 71, 0.6f},  {17321, Event::Touch, 0, 0.5f}, {20000, Event::Off, 64, 0.2f},
        {24007, Event::On, 72, 0.7f},  {30011, Event::Off, 60, 0.3f}, {36000, Event::Off, 67, 0.3f},
        {41003, Event::Off, 71, 0.3f}, {45000, Event::Off, 72, 0.3f}, {52000, Event::On, 55, 1.0f},
        {60000, Event::AllOff, 0, 0.0f},
    };
}

} // namespace

TEST_CASE("auto oscillators sound immediately without midi", "[engine]")
{
    Engine e;
    e.setParams(singleOsc(dd::OscMode::Auto, dd::Waveform::Saw));
    e.prepare(kSr, 512);
    const Stereo s = render(e, 0, 4800, 256, {}, false);
    REQUIRE(db(ddtest::rms(s.l)) > -40.0);
    REQUIRE(db(ddtest::rms(slice(s.l, 0, 480))) > -40.0); // schon in den ersten 10 ms
    REQUIRE(s.l[1] != 0.0f);
}

TEST_CASE("midi oscillator is silent without a note and sounds with one", "[engine]")
{
    Engine e;
    e.setParams(singleOsc(dd::OscMode::Midi, dd::Waveform::Saw));
    e.prepare(kSr, 512);
    const Stereo quiet = render(e, 0, 24000, 256);
    REQUIRE(ddtest::rms(quiet.l) == 0.0);
    REQUIRE(ddtest::rms(quiet.r) == 0.0);

    const std::vector<Event> ev {{24000, Event::On, 60, 0.8f}};
    const Stereo loud = render(e, 24000, 4800, 256, ev);
    REQUIRE(db(ddtest::rms(loud.l)) > -30.0);
}

TEST_CASE("both oscillator keeps its level on note off", "[engine]")
{
    Engine e;
    EngineParams p = singleOsc(dd::OscMode::Both, dd::Waveform::Sine);
    p.root = 48.0f; // 130,8 Hz
    p.env.release = 0.05f;
    e.setParams(p);
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{48000, Event::On, 72, 0.8f}, {96000, Event::Off, 72, 0.5f}};
    const Stereo s = render(e, 0, 144000, 256, ev);

    const auto before = slice(s.l, 9600, 28800);
    const auto during = slice(s.l, 48000 + 9600, 28800);
    const auto after = slice(s.l, 96000 + 9600, 28800);
    const double lb = db(ddtest::rms(before)), ld = db(ddtest::rms(during)), la = db(ddtest::rms(after));
    INFO("before " << lb << " during " << ld << " after " << la);
    REQUIRE(lb > -20.0);
    REQUIRE(std::abs(ld - lb) <= 0.1);
    REQUIRE(std::abs(la - lb) <= 0.1);

    const double fb = estimateFreq(before), fd = estimateFreq(during), fa = estimateFreq(after);
    INFO("freq before " << fb << " during " << fd << " after " << fa);
    REQUIRE(std::abs(fb - 130.81) < 0.5);
    REQUIRE(std::abs(fd - 523.25) < 1.0);
    REQUIRE(std::abs(fa - 130.81) < 0.5);
}

TEST_CASE("envelope is legato", "[engine]")
{
    Engine e;
    EngineParams p = singleOsc(dd::OscMode::Midi, dd::Waveform::Sine);
    p.osc[1].mode = dd::OscMode::Midi;
    p.env = {0.05f, 0.0f, 0.05f, 0.5f, 0.2f};
    e.setParams(p);
    e.prepare(kSr, 512);

    // Ereignisse: Note 60 bei 0, Note 64 bei 0,3 s, Off 60 bei 0,5 s, Off 64 bei 0,7 s.
    const std::vector<Event> ev {{0, Event::On, 60, 0.8f}, {14400, Event::On, 64, 0.8f},
                                 {24000, Event::Off, 60, 0.5f}, {33600, Event::Off, 64, 0.5f}};
    std::vector<float> envTrace;
    std::size_t next = 0;
    float buf[Engine::kGrid * 2];
    for (std::int64_t t = 0; t < 52800; t += Engine::kGrid)
    {
        while (next < ev.size() && ev[next].at <= t)
            apply(e, ev[next++]);
        e.process(buf, buf + Engine::kGrid, Engine::kGrid, hostAt(t));
        envTrace.push_back(e.meter().envelope);
    }
    auto envAt = [&](double sec) { return envTrace[static_cast<std::size_t>(sec * kSr / Engine::kGrid)]; };

    REQUIRE(std::abs(envAt(0.25) - 0.5f) < 0.01f); // Sustain erreicht
    // Zweite Note: kein Neustart (kein Einbruch, keine neue Attack-Spitze)
    for (double t = 0.3; t < 0.69; t += 0.005)
    {
        INFO("t = " << t);
        REQUIRE(std::abs(envAt(t) - 0.5f) < 0.01f);
    }
    // Release erst nach der letzten Note-Off
    REQUIRE(envAt(0.75) < 0.45f);
    REQUIRE(envAt(0.95) == 0.0f);
}

TEST_CASE("note storm does not hang", "[engine]")
{
    Engine e;
    EngineParams p;
    for (auto& o : p.osc)
    {
        o.mode = dd::OscMode::Midi;
        o.level = 0.5f;
    }
    p.delay.wetDry = 0.0f; // Bandrauschen des Delays liegt nahe -90 dBFS
    p.reverb.decay = 1.0f;
    e.setParams(p);
    e.prepare(kSr, 512);

    dd::Rng rng(1234);
    std::vector<Event> ev;
    std::array<bool, 128> held {};
    int heldCount = 0, maxHeld = 0;
    std::int64_t t = 0;
    for (int i = 0; i < 1000; ++i)
    {
        t += static_cast<std::int64_t>(rng.next01() * 200.0f);
        const int note = 36 + static_cast<int>(rng.next01() * 48.0f);
        const bool on = rng.next01() < 0.6f;
        ev.push_back({t, on ? Event::On : Event::Off, note, rng.next01()});
        if (on && !held[static_cast<std::size_t>(note)])
            ++heldCount;
        if (!on && held[static_cast<std::size_t>(note)])
            --heldCount;
        held[static_cast<std::size_t>(note)] = on;
        maxHeld = std::max(maxHeld, heldCount);
    }
    REQUIRE(maxHeld > 4);
    const std::int64_t end = t + 1;
    ev.push_back({end, Event::AllOff, 0, 0.0f});
    const int total = static_cast<int>(end) + 1 + static_cast<int>(5.5 * kSr);
    const Stereo s = render(e, 0, total, 256, ev);
    REQUIRE(allFinite(s.l));
    REQUIRE(allFinite(s.r));
    const std::size_t tail = static_cast<std::size_t>(end + 1 + static_cast<std::int64_t>(5.0 * kSr));
    const double level = db(std::max(ddtest::rms(slice(s.l, tail, 24000)), ddtest::rms(slice(s.r, tail, 24000))));
    INFO("tail " << level << " dBFS");
    REQUIRE(level < -90.0);
}

TEST_CASE("identical output for block sizes 1, 7, 64, 256, 4096", "[engine]")
{
    const EngineParams p = richParams(77);
    const auto ev = richEvents();
    constexpr int total = 72000;

    Engine ref;
    ref.setParams(p);
    ref.prepare(kSr, 4096);
    const Stereo r = render(ref, 0, total, 4096, ev);
    REQUIRE(allFinite(r.l));
    REQUIRE(db(ddtest::rms(r.l)) > -50.0);

    for (int block : {1, 7, 64, 256})
    {
        INFO("block " << block);
        Engine e;
        e.setParams(p);
        e.prepare(kSr, 4096);
        const Stereo s = render(e, 0, total, block, ev);
        REQUIRE(bitEqual(s.l, r.l));
        REQUIRE(bitEqual(s.r, r.r));
    }
}

TEST_CASE("prepare twice with another sample rate stays finite", "[engine]")
{
    Engine e;
    const EngineParams p = richParams(3);
    e.setParams(p);
    e.prepare(48000.0, 512);
    const auto ev = richEvents();
    const Stereo a = render(e, 0, 48000, 512, ev);
    REQUIRE(allFinite(a.l));

    e.prepare(96000.0, 1024);
    const Stereo b = render(e, 0, 96000, 1024, {{0, Event::On, 60, 0.8f}}, true, 96000.0);
    REQUIRE(allFinite(b.l));
    REQUIRE(allFinite(b.r));
    REQUIRE(db(ddtest::rms(b.l)) > -50.0);

    e.prepare(44100.0, 64);
    const Stereo c = render(e, 0, 44100, 64, {{0, Event::On, 62, 0.8f}}, true, 44100.0);
    REQUIRE(allFinite(c.l));
    REQUIRE(allFinite(c.r));
    REQUIRE(db(ddtest::rms(c.l)) > -50.0);
}

TEST_CASE("same seed same audio, different seed different audio", "[engine]")
{
    auto make = [](std::uint32_t seed) {
        EngineParams p;
        p.seed = seed;
        p.osc[0].level = 0.4f;
        for (std::size_t i = 1; i < 4; ++i)
            p.osc[i].level = 0.0f;
        p.lfo[0].rateHz = 2.0f;
        p.lfo[0].rateDrift = 1.0f;
        p.drift[0].rateHz = 3.0f;
        p.filter.cutoffHz = 1000.0f;
        p.slots[0] = slot(Source::Drift1, Target::Osc1Pitch, 0.5f);
        p.slots[1] = slot(Source::Lfo1, Target::FilterCutoff, 0.5f);
        Engine e;
        e.setParams(p);
        e.prepare(kSr, 512);
        return render(e, 0, 96000, 512);
    };
    const Stereo a = make(11), b = make(11), c = make(12);
    REQUIRE(bitEqual(a.l, b.l));
    REQUIRE(bitEqual(a.r, b.r));
    REQUIRE_FALSE(bitEqual(a.l, c.l));
    // deutlich verschieden, nicht nur im letzten Bit
    double diff = 0.0;
    for (std::size_t i = 0; i < a.l.size(); ++i)
        diff += std::abs(static_cast<double>(a.l[i]) - c.l[i]);
    REQUIRE(diff / static_cast<double>(a.l.size()) > 1e-3);
}

TEST_CASE("matrix routes lfo to cutoff", "[engine]")
{
    // Sägezahn 187,5 Hz (genau auf einem FFT-Bin), Tiefpass 1 kHz, LFO 1 mit 11,71875 Hz (16 Bins)
    auto make = [](float amount) {
        EngineParams p = singleOsc(dd::OscMode::Auto, dd::Waveform::Saw);
        p.bypass = {false, true, true, true};
        p.root = 69.0f;
        p.osc[0].semitones = 12.0f * std::log2(187.5f / 440.0f);
        p.filter = {1000.0f, 0.3f, 0.0f, 0.0f, 1.0f};
        p.lfo[0].rateHz = 11.71875f;
        p.slots[0] = slot(Source::Lfo1, Target::FilterCutoff, amount);
        Engine e;
        e.setParams(p);
        e.prepare(kSr, 512);
        render(e, 0, 4800, 512, {}, false);
        return render(e, 4800, 65536, 512, {}, false).l;
    };
    constexpr std::size_t n = 65536;
    const double binHz = kSr / static_cast<double>(n);
    auto sidebandRatio = [&](const std::vector<float>& x) {
        const auto m = ddtest::magnitudeSpectrum(x, n);
        double harm = 0.0, side = 0.0;
        for (int k = 3; k <= 8; ++k) // Obertöne um die Grenzfrequenz
        {
            const auto b = static_cast<std::size_t>(std::lround(187.5 * k / binHz));
            harm += m[b];
            side += m[b - 16] + m[b + 16];
        }
        return side / harm;
    };
    const double off = sidebandRatio(make(0.0f));
    const double on = sidebandRatio(make(0.5f));
    INFO("sidebands off " << db(off) << " dB, on " << db(on) << " dB");
    REQUIRE(on > 0.05);
    REQUIRE(on > 30.0 * off);
}

TEST_CASE("modulator on modulator works", "[engine]")
{
    // LFO 1 (1 Hz) wird von Drift 1 in der Rate moduliert; gemessen über den Meter.
    auto crossings = [](float amount) {
        EngineParams p = singleOsc(dd::OscMode::Auto, dd::Waveform::Sine);
        p.lfo[0].rateHz = 1.0f;
        p.drift[0].rateHz = 0.5f;
        p.slots[0] = slot(Source::Drift1, Target::Lfo1Rate, amount);
        Engine e;
        e.setParams(p);
        e.prepare(kSr, 512);
        float buf[2 * Engine::kGrid];
        std::vector<float> trace;
        for (int t = 0; t < 20 * 48000; t += Engine::kGrid)
        {
            e.process(buf, buf + Engine::kGrid, Engine::kGrid, dd::HostTime {});
            trace.push_back(e.meter().lfo[0]);
        }
        int c = 0;
        for (std::size_t i = 1; i < trace.size(); ++i)
            c += (trace[i - 1] < 0.0f && trace[i] >= 0.0f) ? 1 : 0;
        return c;
    };
    const int plain = crossings(0.0f);
    const int modded = crossings(1.0f);
    INFO("plain " << plain << " modulated " << modded);
    REQUIRE(std::abs(plain - 20) <= 1);
    REQUIRE(std::abs(modded - plain) >= 5);
}

TEST_CASE("cpu budget", "[engine][cpu]")
{
#ifndef NDEBUG
    SKIP("CPU budget is only measured in Release builds");
#else
    // Nur auf Anforderung (build.ps1 test setzt DD_CPU_BUDGET=1): auf geteilten CI-Runnern ist die
    // Wanduhr-Messung nicht verlässlich. Die Grenze selbst bleibt 1 s.
    if (!cpuBudgetEnabled())
        SKIP("CPU budget not measured: set DD_CPU_BUDGET=1 to enforce the 1 s limit");
    EngineParams p = richParams(5);
    for (auto& o : p.osc)
        o.mode = dd::OscMode::Both;
    p.osc[3].wave = dd::Waveform::Saw;
    p.shimmer.mix = 0.3f;
    p.delay.sync = false;
    // gefüllte Matrix: alle 32 Slots aktiv, quer über alle Zielgruppen
    const Source srcs[] = {Source::Lfo1, Source::Lfo2, Source::Lfo3, Source::Lfo4, Source::Drift1,
                           Source::Drift2, Source::Drift3, Source::Drift4, Source::Random1, Source::Random2,
                           Source::Envelope, Source::ModWheel};
    for (int i = 0; i < dd::kNumSlots; ++i)
    {
        const auto t = static_cast<Target>((i * 7) % static_cast<int>(Target::Count));
        p.slots[static_cast<std::size_t>(i)] = slot(srcs[i % 12], t, 0.1f);
    }
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 256);
    e.noteOn(48, 0.8f);
    e.noteOn(55, 0.8f);
    e.noteOn(60, 0.8f);
    e.noteOn(64, 0.8f);
    std::vector<float> l(256), r(256);
    constexpr int blocks = 48000 * 10 / 256;
    double sumSq = 0.0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; ++b)
    {
        e.process(l.data(), r.data(), 256, hostAt(static_cast<std::int64_t>(b) * 256));
        for (int i = 0; i < 256; ++i)
            sumSq += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double outRms = std::sqrt(sumSq / (static_cast<double>(blocks) * 256.0));
    WARN("engine cpu: " << secs << " s for 10 s of audio (" << 100.0 * secs / 10.0 << " % of a core), output rms "
                        << db(outRms) << " dBFS");
    REQUIRE(std::isfinite(outRms));
    REQUIRE(outRms > 1e-3); // die Messung lief über echtes Audio, nicht über Stille
    REQUIRE(secs < 1.0);
#endif
}

TEST_CASE("reseed restores the prepared state of the new seed", "[engine]")
{
    EngineParams p;
    p.seed = 5;
    p.osc[0].level = 0.4f;
    p.drift[0].rateHz = 3.0f;
    p.lfo[0].rateDrift = 1.0f;
    p.slots[0] = slot(Source::Drift1, Target::Osc1Pitch, 0.3f);
    p.slots[1] = slot(Source::Lfo1, Target::FilterCutoff, 0.3f);
    p.filter.cutoffHz = 2000.0f;

    Engine a;
    a.setParams(p);
    a.prepare(kSr, 512);
    render(a, 0, 24000, 512);
    a.reseed(9);
    REQUIRE(a.seed() == 9u);
    const Stereo ra = render(a, 0, 48000, 512);

    EngineParams p9 = p;
    p9.seed = 9;
    Engine b;
    b.setParams(p9);
    b.prepare(kSr, 512);
    const Stereo rb = render(b, 0, 48000, 512);
    REQUIRE(bitEqual(ra.l, rb.l));
    REQUIRE(bitEqual(ra.r, rb.r));

    // Seed nur über setParams geändert: wirkt erst mit prepare()
    Engine c;
    c.setParams(p);
    c.prepare(kSr, 512);
    c.setParams(p9);
    REQUIRE(c.seed() == 5u);
    c.prepare(kSr, 512);
    REQUIRE(c.seed() == 9u);
    const Stereo rc = render(c, 0, 48000, 512);
    REQUIRE(bitEqual(rc.l, rb.l));
}

TEST_CASE("every modulator instance has its own random stream", "[engine]")
{
    EngineParams p = singleOsc(dd::OscMode::Auto, dd::Waveform::Sine);
    for (auto& d : p.drift)
        d = {5.0f, 1.0f, 0.0f};
    for (auto& l : p.lfo)
        l.shape = dd::LfoShape::SampleHold;
    for (auto& r : p.random)
        r.rateHz = 10.0f;
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 512);
    float buf[2 * Engine::kGrid];
    double dDrift = 0.0, dLfo = 0.0, dRandom = 0.0;
    for (int t = 0; t < 48000; t += Engine::kGrid)
    {
        e.process(buf, buf + Engine::kGrid, Engine::kGrid, dd::HostTime {});
        const auto& m = e.meter();
        dDrift += std::abs(m.drift[0] - m.drift[1]) + std::abs(m.drift[2] - m.drift[3]);
        dLfo += std::abs(m.lfo[0] - m.lfo[1]) + std::abs(m.lfo[2] - m.lfo[3]);
        dRandom += std::abs(m.random[0] - m.random[1]);
    }
    REQUIRE(dDrift > 10.0);
    REQUIRE(dLfo > 10.0);
    REQUIRE(dRandom > 10.0);
}

TEST_CASE("non-finite modulation and host time do not reach the output", "[engine]")
{
    EngineParams p = richParams(8);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    p.slots[12] = slot(Source::Lfo1, Target::FilterCutoff, nan);
    p.slots[13] = slot(Source::Lfo2, Target::Osc1Pitch, inf);
    p.slots[14] = slot(Source::Drift1, Target::Lfo1Phase, 1.0f);
    p.slots[15] = slot(Source::Lfo1, static_cast<Target>(999), 1.0f);
    p.slots[16] = slot(Source::Lfo1, Target::OutputVolume, 50.0f);
    p.lfo[3].phase = 1e9f;
    p.lfo[2].rateHz = nan;
    p.filter.cutoffHz = nan;
    p.delay.timeSeconds = inf;
    p.osc[0].semitones = nan;
    p.osc[1].level = inf;
    p.reverb.decay = -inf;
    p.root = nan;
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 256);
    e.noteOn(60, nan);
    e.noteOn(64, 0.5f);
    e.controlChange(74, inf);
    e.pitchBend(nan);

    std::vector<float> l(256), r(256);
    bool finite = true;
    double energy = 0.0;
    for (int b = 0; b < 400; ++b)
    {
        dd::HostTime h;
        h.valid = true;
        switch (b % 4)
        {
        case 0: h.bpm = 0.0; break;
        case 1: h.bpm = std::numeric_limits<double>::quiet_NaN(); break;
        case 2: h.bpm = 120.0; h.seconds = std::numeric_limits<double>::quiet_NaN(); break;
        default: h.bpm = -5.0; h.ppqPosition = std::numeric_limits<double>::infinity(); break;
        }
        e.process(l.data(), r.data(), 256, h);
        finite = finite && allFinite(l) && allFinite(r);
        energy += ddtest::rms(l);
        const auto& m = e.meter();
        for (int i = 0; i < 4; ++i)
            finite = finite && std::isfinite(m.lfo[i]) && std::isfinite(m.drift[i]);
    }
    REQUIRE(finite);
    REQUIRE(energy > 0.0);
}

TEST_CASE("final output guard replaces non-finite samples", "[engine]")
{
    float l[4] = {0.5f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -0.25f};
    float r[4] = {-std::numeric_limits<float>::infinity(), 0.1f, 0.0f, std::numeric_limits<float>::quiet_NaN()};
    Engine::sanitizeOutput(l, r, 4);
    REQUIRE(l[0] == 0.5f);
    REQUIRE(l[1] == 0.0f);
    REQUIRE(l[2] == 0.0f);
    REQUIRE(l[3] == -0.25f);
    REQUIRE(r[0] == 0.0f);
    REQUIRE(r[1] == 0.1f);
    REQUIRE(r[2] == 0.0f);
    REQUIRE(r[3] == 0.0f);
}

TEST_CASE("modulation is applied in the natural unit of the target", "[engine]")
{
    // Oktav-Ziele multiplikativ
    REQUIRE(std::abs(Engine::modulatedValue(Target::FilterCutoff, 1000.0f, 0.2f) - 2000.0f) < 0.01f);
    REQUIRE(std::abs(Engine::modulatedValue(Target::FilterCutoff, 1000.0f, -0.4f) - 250.0f) < 0.01f);
    REQUIRE(Engine::modulatedValue(Target::FilterCutoff, 1000.0f, 1.0f) == 20000.0f); // geklemmt
    REQUIRE(std::abs(Engine::modulatedValue(Target::DelayTime, 0.5f, 0.5f) - 1.0f) < 1e-5f);
    REQUIRE(std::abs(Engine::modulatedValue(Target::Lfo1Rate, 2.0f, 0.25f) - 4.0f) < 1e-4f);
    // Einheits-Ziele additiv
    REQUIRE(std::abs(Engine::modulatedValue(Target::Osc1Pitch, 0.0f, 0.5f) - 12.0f) < 1e-5f);
    REQUIRE(std::abs(Engine::modulatedValue(Target::Osc2FineTune, 10.0f, 0.1f) - 20.0f) < 1e-4f);
    REQUIRE(std::abs(Engine::modulatedValue(Target::OutputVolume, -6.0f, 0.25f) - 0.0f) < 1e-5f);
    REQUIRE(std::abs(Engine::modulatedValue(Target::TextureBitDepth, 16.0f, -1.0f) - 1.0f) < 1e-5f);
    // normierte Ziele additiv und geklemmt
    REQUIRE(std::abs(Engine::modulatedValue(Target::FilterResonance, 0.3f, 0.2f) - 0.5f) < 1e-6f);
    REQUIRE(Engine::modulatedValue(Target::FilterMix, 0.8f, 0.5f) == 1.0f);
    REQUIRE(Engine::modulatedValue(Target::OutputPan, 0.0f, -2.0f) == -1.0f);
    REQUIRE(Engine::modulatedValue(Target::Lfo1Phase, 0.75f, 0.5f) == 0.25f); // Phase gewickelt
    // nicht endliche Modulation wird ignoriert
    REQUIRE(Engine::modulatedValue(Target::FilterCutoff, 1000.0f, std::numeric_limits<float>::quiet_NaN()) == 1000.0f);

    // Im Klang: Mod Wheel (CC 1 = 1,0) mit Amount 0,5 auf Pitch hebt um eine Oktave.
    EngineParams p = singleOsc(dd::OscMode::Auto, dd::Waveform::Sine);
    p.root = 57.0f; // 220 Hz
    p.slots[0] = slot(Source::ModWheel, Target::Osc1Pitch, 0.5f);
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 512);
    const Stereo plain = render(e, 0, 24000, 512);
    e.controlChange(1, 1.0f);
    const Stereo bent = render(e, 24000, 24000, 512);
    REQUIRE(std::abs(estimateFreq(slice(plain.l, 4800, 19200)) - 220.0) < 0.5);
    REQUIRE(std::abs(estimateFreq(slice(bent.l, 4800, 19200)) - 440.0) < 1.0);
}

TEST_CASE("midi oscillator keeps its pitch in the release tail", "[engine]")
{
    EngineParams p = singleOsc(dd::OscMode::Midi, dd::Waveform::Sine);
    p.root = 48.0f;
    p.env = {0.005f, 0.0f, 0.0f, 1.0f, 1.0f};
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{0, Event::On, 69, 0.8f}, {24000, Event::Off, 69, 0.5f}};
    const Stereo s = render(e, 0, 72000, 256, ev);
    const auto tail = slice(s.l, 24000 + 2400, 19200);
    REQUIRE(db(ddtest::rms(tail)) > -40.0);
    REQUIRE(std::abs(estimateFreq(tail) - 440.0) < 1.0);
}

TEST_CASE("stealing a note ducks without a click", "[engine]")
{
    // Nur ein MIDI-Oszillator: die zweite Note stiehlt ihn. Sinus, Sustain 1, Pegel 0,5, Mitte.
    EngineParams p = singleOsc(dd::OscMode::Midi, dd::Waveform::Sine);
    p.env = {0.001f, 0.0f, 0.0f, 1.0f, 0.1f};
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{0, Event::On, 60, 0.8f}, {24011, Event::On, 72, 0.8f}};
    const Stereo s = render(e, 0, 48000, 256, ev);

    // Amplitude A = 0,5 * cos(pi/4); größter natürlicher Schritt eines Sinus: A * 2 pi f / sr.
    const double amp = 0.5 * std::cos(3.14159265358979 / 4.0);
    const double bound = 1.05 * amp * 2.0 * 3.14159265358979 * 523.25 / kSr;
    double maxStep = 0.0;
    for (std::size_t i = 24000 - 2400; i < 24000 + 4800; ++i)
        maxStep = std::max(maxStep, static_cast<double>(std::abs(s.l[i] - s.l[i - 1])));
    INFO("max step " << maxStep << " bound " << bound);
    REQUIRE(maxStep <= bound);

    // Das Ducking ist sichtbar: im Fenster nach dem Stehlen fällt der Pegel kurz auf (fast) 0.
    double minPeak = 1.0;
    for (std::size_t w = 24011; w < 24011 + 960; w += 24)
    {
        double peak = 0.0;
        for (std::size_t i = w; i < w + 24; ++i)
            peak = std::max(peak, static_cast<double>(std::abs(s.l[i])));
        minPeak = std::min(minPeak, peak);
    }
    REQUIRE(minPeak < 0.1 * amp);
    // und danach klingt die neue Tonhöhe mit vollem Pegel
    const auto after = slice(s.l, 24011 + 2400, 19200);
    REQUIRE(std::abs(estimateFreq(after) - 523.25) < 1.0);
    REQUIRE(std::abs(db(ddtest::rms(after)) - db(amp / std::sqrt(2.0))) < 0.1);
}

TEST_CASE("all notes off cancels a steal in flight, no ghost note in the release tail", "[engine]")
{
    // Ein MIDI-Oszillator: die zweite Note stiehlt ihn (5 ms Ducking). Kommt allNotesOff mitten im Ducking,
    // darf die gestohlene Tonhoehe nicht mehr einblenden.
    EngineParams p = singleOsc(dd::OscMode::Midi, dd::Waveform::Sine);
    p.env = {0.001f, 0.0f, 0.0f, 1.0f, 1.0f}; // Release 1 s: die Fahne ueberdauert den Test
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{0, Event::On, 60, 0.8f}, {24000, Event::On, 72, 0.8f}, {24060, Event::AllOff, 0, 0.0f}};
    const Stereo s = render(e, 0, 48000, 256, ev);
    REQUIRE(db(ddtest::rms(slice(s.l, 12000, 9600))) > -30.0); // vorher klingt Note 60

    // 12000 Samples nach allNotesOff: nichts mehr (weder 261 Hz noch 523 Hz)
    const auto tail = slice(s.l, 24060 + 2400, 19200);
    INFO("tail rms " << db(ddtest::rms(tail)) << " dB");
    CHECK(db(ddtest::rms(tail)) < -90.0);
}

TEST_CASE("all notes off keeps the release tail of a held note", "[engine]")
{
    EngineParams p = singleOsc(dd::OscMode::Midi, dd::Waveform::Sine);
    p.env = {0.001f, 0.0f, 0.0f, 1.0f, 1.0f};
    Engine e;
    e.setParams(p);
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{0, Event::On, 60, 0.8f}, {24000, Event::AllOff, 0, 0.0f}};
    const Stereo s = render(e, 0, 48000, 256, ev);
    const auto tail = slice(s.l, 24000 + 2400, 9600);
    CHECK(db(ddtest::rms(tail)) > -30.0);
    CHECK(std::abs(estimateFreq(tail) - 261.63) < 1.0);
}

namespace {
// Größte Magnitude im Bereich +-2 Bins um f.
double peakNear(const std::vector<double>& m, double f, std::size_t n)
{
    const auto b = static_cast<std::size_t>(std::lround(f * static_cast<double>(n) / kSr));
    double p = 0.0;
    for (std::size_t k = b - 2; k <= b + 2; ++k)
        p = std::max(p, m[k]);
    return p;
}

// Vier MIDI-Sinus-Oszillatoren, langer Release (die Fahne läuft noch, wenn die neue Note kommt).
EngineParams releaseTailParams()
{
    EngineParams p;
    for (auto& o : p.osc)
    {
        o.mode = dd::OscMode::Midi;
        o.wave = dd::Waveform::Sine;
        o.level = 0.5f;
    }
    p.env = {0.01f, 0.0f, 0.0f, 1.0f, 1.0f};
    p.bypass = {true, true, true, true};
    return p;
}

// Pegel genau eines Oszillators: Sinus mit Level 0,5 in der Mitte, Sustain 1.
double oneOscDb() { return db(0.5 * std::cos(3.14159265358979 / 4.0) / std::sqrt(2.0)); }
} // namespace

TEST_CASE("retrigger in the release tail does not revive released notes", "[engine]")
{
    // Akkord C-E-G, alle los, nach 0,1 s (Envelope im Release, Voice-Gains noch 1) eine neue Note D.
    Engine e;
    e.setParams(releaseTailParams());
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{0, Event::On, 60, 0.8f},      {0, Event::On, 64, 0.8f},
                                 {0, Event::On, 67, 0.8f},      {24000, Event::Off, 60, 0.5f},
                                 {24000, Event::Off, 64, 0.5f}, {24000, Event::Off, 67, 0.5f},
                                 {28800, Event::On, 62, 0.8f}};
    constexpr std::size_t n = 16384;
    const Stereo s = render(e, 0, 28800 + 2400 + static_cast<int>(n), 256, ev);
    const auto win = slice(s.l, 28800 + 2400, n); // ab 50 ms nach der neuen Note
    const auto m = ddtest::magnitudeSpectrum(win, n);
    const double d = db(peakNear(m, 293.66, n));
    const double c = db(peakNear(m, 261.63, n)), en = db(peakNear(m, 329.63, n)), g = db(peakNear(m, 392.0, n));
    INFO("D " << d << " C " << c << " E " << en << " G " << g << " rms " << db(ddtest::rms(win)));
    REQUIRE(c < d - 30.0);
    REQUIRE(en < d - 30.0);
    REQUIRE(g < d - 30.0);
    // die neue Note klingt, mit dem Pegel genau eines Oszillators
    REQUIRE(std::abs(db(ddtest::rms(win)) - oneOscDb()) < 0.5);
}

TEST_CASE("release and immediate retrigger of the same note is not doubled", "[engine]")
{
    // C und E gehalten, beide los, nach 50 ms E erneut: nur ein Oszillator mit E.
    Engine e;
    e.setParams(releaseTailParams());
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{0, Event::On, 60, 0.8f},      {0, Event::On, 64, 0.8f},
                                 {24000, Event::Off, 60, 0.5f}, {24000, Event::Off, 64, 0.5f},
                                 {26400, Event::On, 64, 0.8f}};
    constexpr std::size_t n = 16384;
    const Stereo s = render(e, 0, 26400 + 2400 + static_cast<int>(n), 256, ev);
    const auto win = slice(s.l, 26400 + 2400, n);
    const auto m = ddtest::magnitudeSpectrum(win, n);
    const double en = db(peakNear(m, 329.63, n)), c = db(peakNear(m, 261.63, n));
    INFO("E " << en << " C " << c << " rms " << db(ddtest::rms(win)) << " one osc " << oneOscDb());
    REQUIRE(c < en - 30.0);
    REQUIRE(std::abs(db(ddtest::rms(win)) - oneOscDb()) < 0.5);
}

TEST_CASE("meter reports the modulated value of each target", "[engine][meter]")
{
    EngineParams p = singleOsc(dd::OscMode::Auto, dd::Waveform::Saw);
    p.filter.cutoffHz = 1000.0f;
    p.bypass = {false, true, true, true};
    p.slots[0] = slot(Source::Lfo1, Target::FilterCutoff, 1.0f);
    p.lfo[0].rateHz = 5.0f;
    p.lfo[0].depth = 1.0f;
    p.output.pan = 0.25f;

    Engine e;
    e.prepare(kSr, 512);
    e.setParams(p);

    float lo = 1.0e9f, hi = -1.0e9f;
    for (int i = 0; i < 40; ++i)
    {
        render(e, static_cast<std::int64_t>(i) * 512, 512, 512);
        const float c = e.meter().targetMod[static_cast<std::size_t>(Target::FilterCutoff)];
        lo = std::min(lo, c);
        hi = std::max(hi, c);
        // an unrouted target reports its base value (the parameter) at all times
        CHECK(e.meter().targetMod[static_cast<std::size_t>(Target::OutputPan)] == Catch::Approx(0.25f));
        CHECK(e.meter().targetMod[static_cast<std::size_t>(Target::FilterResonance)] == Catch::Approx(p.filter.resonance));
    }
    // amount 1 on the cutoff = +-5 octaves around 1 kHz, clamped to the parameter range
    CHECK(lo < 500.0f);
    CHECK(hi > 2000.0f);
    CHECK(lo >= 20.0f);
    CHECK(hi <= 20000.0f);
}

// ---------------------------------------------------------------------------------------------
// Pitch Bend fest verdrahtet: +-2 Halbtoene auf MIDI- und BOTH-Oszillatoren, AUTO unberuehrt (R22)

namespace {
constexpr double kBendUp = 493.8833; // 440 Hz + 2 Halbtoene
constexpr double kBendDown = 391.9954;

EngineParams bendParams(dd::OscMode mode)
{
    EngineParams p = singleOsc(mode, dd::Waveform::Sine);
    p.root = 69.0f; // AUTO: 440 Hz
    p.env = {0.005f, 0.0f, 0.0f, 1.0f, 1.0f};
    return p;
}
} // namespace

TEST_CASE("pitch bend moves a midi oscillator by two semitones", "[engine][bend]")
{
    Engine e;
    e.setParams(bendParams(dd::OscMode::Midi));
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{0, Event::On, 69, 0.8f},
                                 {24000, Event::Bend, 0, 1.0f},
                                 {48000, Event::Bend, 0, -1.0f},
                                 {72000, Event::Bend, 0, 0.0f}};
    const Stereo s = render(e, 0, 96000, 256, ev);
    CHECK(std::abs(estimateFreq(slice(s.l, 4800, 14400)) - 440.0) < 0.5);
    CHECK(std::abs(estimateFreq(slice(s.l, 24000 + 4800, 14400)) - kBendUp) < 0.7);
    CHECK(std::abs(estimateFreq(slice(s.l, 48000 + 4800, 14400)) - kBendDown) < 0.7);
    CHECK(std::abs(estimateFreq(slice(s.l, 72000 + 4800, 14400)) - 440.0) < 0.5);
    // halber Ausschlag = ein Halbton
    Engine h;
    h.setParams(bendParams(dd::OscMode::Midi));
    h.prepare(kSr, 512);
    const Stereo half = render(h, 0, 24000, 256, {{0, Event::On, 69, 0.8f}, {2000, Event::Bend, 0, 0.5f}});
    CHECK(std::abs(estimateFreq(slice(half.l, 9600, 14400)) - 466.164) < 0.7);
}

TEST_CASE("pitch bend does not move an auto oscillator", "[engine][bend]")
{
    Engine e;
    e.setParams(bendParams(dd::OscMode::Auto));
    e.prepare(kSr, 512);
    const std::vector<Event> ev {{12000, Event::Bend, 0, 1.0f}};
    const Stereo s = render(e, 0, 48000, 256, ev);
    CHECK(std::abs(estimateFreq(slice(s.l, 4800, 4800)) - 440.0) < 0.5);
    CHECK(std::abs(estimateFreq(slice(s.l, 24000, 14400)) - 440.0) < 0.5);

    // und bit-identisch zu einem Lauf ohne Bend
    Engine n;
    n.setParams(bendParams(dd::OscMode::Auto));
    n.prepare(kSr, 512);
    const Stereo plain = render(n, 0, 48000, 256, {});
    CHECK(bitEqual(s.l, plain.l));
    CHECK(bitEqual(s.r, plain.r));
}

TEST_CASE("pitch bend on a both oscillator only applies while a note is held", "[engine][bend]")
{
    Engine e;
    e.setParams(bendParams(dd::OscMode::Both));
    e.prepare(kSr, 512);
    // Bend ohne Note: der feste Ton (Root) bleibt; mit Note 69 (440 Hz) folgt er dem Bend.
    const std::vector<Event> ev {{2000, Event::Bend, 0, 1.0f},
                                 {24000, Event::On, 69, 0.8f},
                                 {48000, Event::Off, 69, 0.5f}};
    const Stereo s = render(e, 0, 72000, 256, ev);
    CHECK(std::abs(estimateFreq(slice(s.l, 9600, 9600)) - 440.0) < 0.5);
    CHECK(std::abs(estimateFreq(slice(s.l, 24000 + 9600, 14400)) - kBendUp) < 0.7);
    CHECK(std::abs(estimateFreq(slice(s.l, 48000 + 9600, 9600)) - 440.0) < 0.5); // nach Note-Off wieder der feste Ton
}

TEST_CASE("pitch bend at its neutral value changes nothing", "[engine][bend]")
{
    auto ev = richEvents();
    auto neutral = ev;
    for (auto& x : neutral)
        if (x.kind == Event::Bend)
            x.v = 0.0f;
    ev.erase(std::remove_if(ev.begin(), ev.end(), [](const Event& x) { return x.kind == Event::Bend; }), ev.end());

    Engine a, b;
    a.setParams(richParams(77));
    b.setParams(richParams(77));
    a.prepare(kSr, 256);
    b.prepare(kSr, 256);
    const Stereo ra = render(a, 0, 72000, 256, ev);
    const Stereo rb = render(b, 0, 72000, 256, neutral);
    CHECK(bitEqual(ra.l, rb.l));
    CHECK(bitEqual(ra.r, rb.r));
}

TEST_CASE("identical output for all block sizes while the pitch wheel moves", "[engine][bend]")
{
    EngineParams p = richParams(5);
    p.osc[3].mode = dd::OscMode::Both;
    std::vector<Event> ev = richEvents();
    for (int i = 0; i < 40; ++i)
        ev.push_back({1200 + i * 1583, Event::Bend, 0, std::sin(0.37f * static_cast<float>(i))});
    std::stable_sort(ev.begin(), ev.end(), [](const Event& x, const Event& y) { return x.at < y.at; });
    constexpr int total = 72000;

    Engine ref;
    ref.setParams(p);
    ref.prepare(kSr, 4096);
    const Stereo r = render(ref, 0, total, 4096, ev);
    REQUIRE(allFinite(r.l));
    REQUIRE(db(ddtest::rms(r.l)) > -50.0);
    for (int block : {1, 7, 64, 256})
    {
        INFO("block " << block);
        Engine e;
        e.setParams(p);
        e.prepare(kSr, 4096);
        const Stereo s = render(e, 0, total, block, ev);
        CHECK(bitEqual(s.l, r.l));
        CHECK(bitEqual(s.r, r.r));
    }
}
