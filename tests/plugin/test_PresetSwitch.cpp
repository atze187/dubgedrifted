// Preset-Wechsel im Prozessor (harter Wechsel mit kurzer Blende, Spec 7.1 / R17) und die Erkennung
// ungespeicherter Änderungen über presetFingerprint.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ParameterLayout.h"
#include "plugin/presets/BankFormat.h"
#include "tests/plugin/PluginTestUtil.h"

using namespace dd;
using ddtest::setParam;

namespace {

struct Fixture
{
    juce::ScopedJuceInitialiser_GUI gui;
};

// Ein anhaltender Klang ohne MIDI (AUTO-Oszillatoren) mit eigenem Seed; die Parameter kommen von
// einem frischen Prozessor (alle Parameter genannt) plus ein paar Abweichungen.
Preset sound(std::uint32_t seed, double cutoff, double pitch)
{
    DubgedriftedProcessor tmp;
    auto& a = tmp.parameters();
    setParam(a, "dd.filter.cutoff", static_cast<float>(cutoff));
    setParam(a, "dd.osc1.semitones", static_cast<float>(pitch));
    PluginState s = tmp.getPluginState();
    s.seed = seed;
    tmp.setPluginState(s);
    return tmp.captureCurrent("Sound " + juce::String(seed));
}

// Interleaved: nur der linke Kanal zählt für die Vergleiche, beide werden geprüft.
struct Out
{
    std::vector<float> l, r;
};

void render(DubgedriftedProcessor& p, Out& out, int samples, int block)
{
    juce::AudioBuffer<float> buf(2, block);
    for (int done = 0; done < samples; done += block)
    {
        juce::MidiBuffer midi;
        buf.clear();
        p.processBlock(buf, midi);
        for (int i = 0; i < block; ++i)
        {
            out.l.push_back(buf.getSample(0, i));
            out.r.push_back(buf.getSample(1, i));
        }
    }
}

void prepare(DubgedriftedProcessor& p, double sr, int block)
{
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);
}

// Referenz: ein Prozessor, der das Preset vor prepareToPlay bekommt (keine Blende).
Out reference(const Preset& preset, double sr, int block, int samples)
{
    DubgedriftedProcessor r;
    r.loadPreset(preset, "Test");
    prepare(r, sr, block);
    Out out;
    render(r, out, samples, block);
    return out;
}

float maxStep(const std::vector<float>& v, std::size_t from, std::size_t to)
{
    float m = 0.0f;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < std::min(to, v.size()); ++i)
        m = std::max(m, std::abs(v[i] - v[i - 1]));
    return m;
}

float peak(const std::vector<float>& v, std::size_t from, std::size_t to)
{
    float m = 0.0f;
    for (std::size_t i = from; i < std::min(to, v.size()); ++i)
        m = std::max(m, std::abs(v[i]));
    return m;
}

bool approxEq(float a, float b) { return std::abs(a - b) <= 1e-6f + 1e-5f * std::abs(b); }

} // namespace

TEST_CASE("preset switch fades out over 50 ms, switches at the zero point and fades in", "[processor][preset][fade]")
{
    Fixture fx;
    const auto rate = GENERATE(44100.0, 48000.0, 96000.0);
    const auto block = GENERATE(1, 64, 2048, 8192);
    INFO("rate " << rate << " block " << block);
    const Preset a = sound(1111, 900.0, 0.0), b = sound(2222, 2500.0, 7.0);
    const int n = static_cast<int>(std::lround(DubgedriftedProcessor::kPresetFadeSeconds * rate));
    const int before = block * std::max(1, static_cast<int>(0.3 * rate) / block);
    const int total = before + 2 * n + 4 * block;

    const Out ra = reference(a, rate, block, total);
    const Out rb = reference(b, rate, block, total);
    REQUIRE(peak(ra.l, 0, ra.l.size()) > 0.01f);
    REQUIRE(peak(rb.l, 0, rb.l.size()) > 0.01f);

    DubgedriftedProcessor s;
    s.loadPreset(a, "Test");
    prepare(s, rate, block);
    CHECK(s.presetFadeLengthForTest() == n);
    Out out;
    render(s, out, before, block);
    CHECK_FALSE(s.presetFadeActiveForTest());
    s.loadPreset(b, "Test");
    render(s, out, total - before, block);
    CHECK_FALSE(s.presetFadeActiveForTest());
    CHECK(s.engineForTest().seed() == 2222u);
    REQUIRE(out.l.size() == ra.l.size());

    const auto t0 = static_cast<std::size_t>(before);
    const auto un = static_cast<std::size_t>(n);
    // Vor dem Wechsel: unverändert der alte Klang.
    bool same = true;
    for (std::size_t i = 0; i < t0; ++i)
        same = same && out.l[i] == ra.l[i] && out.r[i] == ra.r[i];
    CHECK(same);
    // Ausblenden: der ALTE Klang (eingefrorene Parameter, alter Seed) mal (N-1-j)/N, Nullpunkt nach N Samples.
    int badOut = 0;
    for (std::size_t j = 0; j < un; ++j)
    {
        const float g = static_cast<float>(n - 1 - static_cast<int>(j)) / static_cast<float>(n);
        badOut += approxEq(out.l[t0 + j], ra.l[t0 + j] * g) && approxEq(out.r[t0 + j], ra.r[t0 + j] * g) ? 0 : 1;
    }
    CHECK(badOut == 0);
    // Einblenden: der NEUE Klang von vorn (Neustart am Nullpunkt) mal (m+1)/N, danach voll.
    int badIn = 0;
    for (std::size_t m = 0; m < un; ++m)
    {
        const float g = static_cast<float>(m + 1) / static_cast<float>(n);
        badIn += approxEq(out.l[t0 + un + m], rb.l[m] * g) && approxEq(out.r[t0 + un + m], rb.r[m] * g) ? 0 : 1;
    }
    CHECK(badIn == 0);
    int badAfter = 0;
    for (std::size_t m = un; t0 + un + m < out.l.size(); ++m)
        badAfter += out.l[t0 + un + m] == rb.l[m] ? 0 : 1;
    CHECK(badAfter == 0);

    // Kein Sprung: über den Wechsel hinweg ist kein Schritt größer als in den beiden Klängen selbst.
    const float bound = std::max(maxStep(ra.l, 0, ra.l.size()), maxStep(rb.l, 0, rb.l.size())) + 1e-3f;
    CHECK(maxStep(out.l, t0 - 1, t0 + 2 * un + 2) <= bound);
    CHECK(maxStep(out.r, t0 - 1, t0 + 2 * un + 2) <= bound);
}

TEST_CASE("a hard cut would step: the old sound is loud at the switch point", "[processor][preset][fade]")
{
    // Gegenprobe für die Schranke oben: ohne Blende fiele der alte Klang am Wechsel auf null (die Engine
    // startet neu), und dieser Schritt ist größer als die Schranke.
    Fixture fx;
    const double rate = 48000.0;
    const int block = 64;
    const Preset a = sound(1111, 900.0, 0.0), b = sound(2222, 2500.0, 7.0);
    const int before = block * (static_cast<int>(0.3 * rate) / block);
    const Out ra = reference(a, rate, block, before + 8 * block);
    const Out rb = reference(b, rate, block, before + 8 * block);
    const float bound = std::max(maxStep(ra.l, 0, ra.l.size()), maxStep(rb.l, 0, rb.l.size())) + 1e-3f;
    CHECK(peak(ra.l, static_cast<std::size_t>(before) - 64, static_cast<std::size_t>(before)) > 2.0f * bound);
}

TEST_CASE("a second preset request during the fade wins without a click", "[processor][preset][fade]")
{
    Fixture fx;
    const double rate = 48000.0;
    const int block = GENERATE(64, 2048);
    INFO("block " << block);
    const Preset a = sound(1111, 900.0, 0.0), b = sound(2222, 2500.0, 7.0), c = sound(3333, 1500.0, -5.0),
                 d = sound(4444, 4000.0, 12.0);
    const int n = static_cast<int>(std::lround(DubgedriftedProcessor::kPresetFadeSeconds * rate));
    const int before = block * std::max(1, static_cast<int>(0.3 * rate) / block);
    const int total = before + 8 * n + 8 * block;
    const Out ra = reference(a, rate, block, total), rc = reference(c, rate, block, total),
              rd = reference(d, rate, block, total);

    SECTION("during the fade-out: the latest preset is applied at the same zero point, the other never sounds")
    {
        DubgedriftedProcessor s;
        s.loadPreset(a, "Test");
        prepare(s, rate, block);
        Out out;
        render(s, out, before, block);
        s.loadPreset(b, "Test");
        render(s, out, block, block); // ein Block der Ausblendung (64 und 2048 < n = 2400: noch vor dem Nullpunkt)
        if (block < n)
        {
            REQUIRE(s.presetFadeActiveForTest());
            s.loadPreset(c, "Test");
            render(s, out, total - before - block, block);
            CHECK(s.engineForTest().seed() == 3333u);
            CHECK(s.getPluginState().seed == 3333u);
            const auto t0 = static_cast<std::size_t>(before), un = static_cast<std::size_t>(n);
            int bad = 0;
            for (std::size_t m = 0; m < un; ++m)
                bad += approxEq(out.l[t0 + un + m], rc.l[m] * static_cast<float>(m + 1) / static_cast<float>(n)) ? 0 : 1;
            CHECK(bad == 0);
            const float bound = std::max(maxStep(ra.l, 0, ra.l.size()), maxStep(rc.l, 0, rc.l.size())) + 1e-3f;
            CHECK(maxStep(out.l, t0 - 1, out.l.size()) <= bound);
        }
    }
    SECTION("during the fade-in: fades out again from the current gain, then the latest preset fades in")
    {
        DubgedriftedProcessor s;
        s.loadPreset(a, "Test");
        prepare(s, rate, block);
        Out out;
        render(s, out, before, block);
        s.loadPreset(c, "Test");
        // Bis in die Einblendung rendern: Nullpunkt bei before + n.
        const int zero1 = before + n;
        while (static_cast<int>(out.l.size()) <= zero1)
            render(s, out, block, block);
        const int b1 = static_cast<int>(out.l.size()); // die nächste Anfrage gilt ab diesem Blockanfang
        const int p = b1 - zero1;                      // eingeblendete Samples (Verstärkung p/n)
        s.loadPreset(d, "Test");
        render(s, out, total - b1, block);
        CHECK(s.engineForTest().seed() == 4444u);
        CHECK_FALSE(s.presetFadeActiveForTest());

        const float bound =
            std::max({maxStep(ra.l, 0, ra.l.size()), maxStep(rc.l, 0, rc.l.size()), maxStep(rd.l, 0, rd.l.size())}) + 1e-3f;
        CHECK(maxStep(out.l, static_cast<std::size_t>(before) - 1, out.l.size()) <= bound);
        CHECK(maxStep(out.r, static_cast<std::size_t>(before) - 1, out.r.size()) <= bound);

        if (p < n)
        {
            // Ausblenden ab p/n: nach p Samples ist der zweite Nullpunkt erreicht, dann kommt D von vorn.
            const auto zero2 = static_cast<std::size_t>(b1 + p);
            int bad = 0;
            for (int j = 0; j < p; ++j)
            {
                const auto at = static_cast<std::size_t>(b1 + j);
                const float g = static_cast<float>(p - 1 - j) / static_cast<float>(n);
                bad += approxEq(out.l[at], rc.l[at - static_cast<std::size_t>(zero1)] * g) ? 0 : 1;
            }
            for (int m = 0; m < n; ++m)
                bad += approxEq(out.l[zero2 + static_cast<std::size_t>(m)], rd.l[static_cast<std::size_t>(m)] * static_cast<float>(m + 1) / static_cast<float>(n)) ? 0 : 1;
            CHECK(bad == 0);
        }
    }
}

TEST_CASE("a preset loaded while no audio runs applies with the next prepareToPlay", "[processor][preset][fade]")
{
    Fixture fx;
    DubgedriftedProcessor s;
    prepare(s, 48000.0, 256);
    Out out;
    render(s, out, 256, 256);
    s.loadPreset(sound(5555, 700.0, 3.0), "Test");
    prepare(s, 48000.0, 256);
    CHECK_FALSE(s.presetFadeActiveForTest());
    render(s, out, 256, 256);
    CHECK(s.engineForTest().seed() == 5555u);
}

TEST_CASE("unsaved changes: every ingredient of the sound counts", "[processor][preset][fingerprint]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    Preset base = sound(77, 1200.0, 0.0);
    base.state.slots[3] = {true, Source::Lfo2, Target::FilterCutoff, 0.0f, Source::None, true};
    base.state.slots[12] = {true, Source::Drift1, Target::Osc2Level, 0.25f, Source::Lfo1, false};
    base.parameters = parametersWith(base.parameters, slotAmountId(3), 0.5);
    p.loadPreset(base, "Bank");
    REQUIRE_FALSE(p.hasUnsavedChanges());
    CHECK(p.activePreset().bank == "Bank");
    CHECK(p.activePreset().name == "Sound 77");

    const auto edit = [&p](const std::function<void(PluginState&)>& f) {
        auto s = p.getPluginState();
        f(s);
        p.setPluginState(s);
    };
    struct Case
    {
        const char* what;
        std::function<void()> change;
        bool dirty;
    };
    const std::vector<Case> cases {
        {"host parameter", [&] { setParam(p.parameters(), "dd.reverb.mix", 0.77f); }, true},
        {"slot 1-8 amount (APVTS)", [&] { setParam(p.parameters(), slotAmountId(3), -0.25f); }, true},
        {"slot 1-8 amount in PluginState only (not authoritative)", [&] { edit([](PluginState& s) { s.slots[3].amount = 0.9f; }); }, false},
        {"slot 9-32 amount", [&] { edit([](PluginState& s) { s.slots[12].amount = -0.5f; }); }, true},
        {"slot source", [&] { edit([](PluginState& s) { s.slots[12].source = Source::Random2; }); }, true},
        {"slot target", [&] { edit([](PluginState& s) { s.slots[3].target = Target::Osc1Pitch; }); }, true},
        {"slot polarity", [&] { edit([](PluginState& s) { s.slots[3].bipolarSource = false; }); }, true},
        {"slot amount mod", [&] { edit([](PluginState& s) { s.slots[12].amountMod = Source::Envelope; }); }, true},
        {"slot on", [&] { edit([](PluginState& s) { s.slots[12].on = false; }); }, true},
        {"group on", [&] { p.setGroupOn(2, false); }, true},
        {"group name", [&] { p.setGroupName(1, "Bass"); }, true},
        {"fx order", [&] { p.setFxOrder({FxBlock::Space, FxBlock::Delay, FxBlock::Texture, FxBlock::Filter}); }, true},
        {"fx bypass", [&] { p.setFxBypass(FxBlock::Delay, true); }, true},
        {"seed", [&] { edit([](PluginState& s) { s.seed = 78; }); }, true},
        {"seed mode", [&] { edit([](PluginState& s) { s.randomSeedOnLoad = true; }); }, true},
    };
    for (const auto& c : cases)
    {
        INFO(c.what);
        p.loadPreset(base, "Bank");
        REQUIRE_FALSE(p.hasUnsavedChanges());
        c.change();
        CHECK(p.hasUnsavedChanges() == c.dirty);
    }

    // Speichern macht den aktuellen Klang zur Referenz.
    p.setFxBypass(FxBlock::Delay, true);
    REQUIRE(p.hasUnsavedChanges());
    p.setActivePreset("Bank", "Saved");
    CHECK_FALSE(p.hasUnsavedChanges());
    CHECK(p.activePreset().name == "Saved");
}

TEST_CASE("without an active preset the default sound is the reference", "[processor][preset][fingerprint]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    CHECK(p.activePreset().name.isEmpty());
    CHECK_FALSE(p.hasUnsavedChanges());
    setParam(p.parameters(), "dd.filter.cutoff", 321.0f);
    CHECK(p.hasUnsavedChanges());
}

TEST_CASE("the active preset survives the host state and stays clean, also in random seed mode (the seed is kept)", "[processor][preset][state]")
{
    Fixture fx;
    for (const bool random : {false, true})
    {
        INFO("random " << random);
        DubgedriftedProcessor p;
        Preset pr = sound(99, 800.0, 0.0);
        pr.state.randomSeedOnLoad = random;
        p.loadPreset(pr, "Mine");
        juce::MemoryBlock mb;
        p.getStateInformation(mb);

        DubgedriftedProcessor q;
        q.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        CHECK(q.activePreset().bank == "Mine");
        CHECK(q.activePreset().name == "Sound 99");
        CHECK_FALSE(q.hasUnsavedChanges());
        CHECK(q.getPluginState().seed == p.getPluginState().seed); // der Host zieht keinen neuen Seed (R20)

        // Verändert gespeichert -> bleibt verändert.
        setParam(p.parameters(), "dd.reverb.mix", 0.66f);
        REQUIRE(p.hasUnsavedChanges());
        p.getStateInformation(mb);
        DubgedriftedProcessor r;
        r.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        CHECK(r.hasUnsavedChanges());
    }
}

TEST_CASE("a host state load during the fade-in fades out from the current gain and restarts at the zero point", "[processor][preset][fade]")
{
    Fixture fx;
    const double rate = 48000.0;
    const int block = GENERATE(64, 512);
    INFO("block " << block);
    const Preset a = sound(1111, 900.0, 0.0), b = sound(2222, 2500.0, 7.0), c = sound(3333, 1500.0, -5.0);
    const int n = static_cast<int>(std::lround(DubgedriftedProcessor::kPresetFadeSeconds * rate));
    const int before = block * (static_cast<int>(0.3 * rate) / block);
    const int total = before + 6 * n + 8 * block;

    // Host-Zustand mit Preset c (fester Seed): Referenz = dieser Zustand vor prepare geladen.
    juce::MemoryBlock blob;
    {
        DubgedriftedProcessor src;
        src.loadPreset(c, "Test");
        src.getStateInformation(blob);
    }
    Out rc;
    {
        DubgedriftedProcessor r;
        r.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        prepare(r, rate, block);
        render(r, rc, total, block);
    }
    const Out ra = reference(a, rate, block, total), rb = reference(b, rate, block, total);

    DubgedriftedProcessor s;
    s.loadPreset(a, "Test");
    prepare(s, rate, block);
    Out out;
    render(s, out, before, block);
    s.loadPreset(b, "Test");
    const int zero1 = before + n;
    // Bis in die Einblendung, aber nicht bis zu ihrem Ende.
    while (static_cast<int>(out.l.size()) <= zero1 + n / 2)
        render(s, out, block, block);
    const int b1 = static_cast<int>(out.l.size());
    const int p = b1 - zero1;
    REQUIRE(p < n);
    REQUIRE(s.presetFadeActiveForTest());
    s.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    render(s, out, total - b1, block);
    CHECK(s.engineForTest().seed() == 3333u);
    CHECK_FALSE(s.presetFadeActiveForTest());

    // Kein harter Neustart mitten in der Einblendung: b blendet ab p/n aus, nach p Samples kommt c von vorn.
    const auto zero2 = static_cast<std::size_t>(b1 + p);
    int bad = 0;
    for (int j = 0; j < p; ++j)
    {
        const auto at = static_cast<std::size_t>(b1 + j);
        const float g = static_cast<float>(p - 1 - j) / static_cast<float>(n);
        bad += approxEq(out.l[at], rb.l[at - static_cast<std::size_t>(zero1)] * g) ? 0 : 1;
    }
    for (int m = 0; m < n; ++m)
        bad += approxEq(out.l[zero2 + static_cast<std::size_t>(m)],
                        rc.l[static_cast<std::size_t>(m)] * static_cast<float>(m + 1) / static_cast<float>(n)) ? 0 : 1;
    CHECK(bad == 0);
    const float bound =
        std::max({maxStep(ra.l, 0, ra.l.size()), maxStep(rb.l, 0, rb.l.size()), maxStep(rc.l, 0, rc.l.size())}) + 1e-3f;
    CHECK(maxStep(out.l, static_cast<std::size_t>(before) - 1, out.l.size()) <= bound);
}

TEST_CASE("the zero point waits in silence until the requested state has arrived", "[processor][preset][fade]")
{
    Fixture fx;
    const double rate = 48000.0;
    const int block = 256;
    const Preset a = sound(1111, 900.0, 0.0), b = sound(2222, 2500.0, 7.0);
    const int n = static_cast<int>(std::lround(DubgedriftedProcessor::kPresetFadeSeconds * rate));
    const int before = block * 40;
    const Out ra = reference(a, rate, block, before + 4 * n);
    const Out rb = reference(b, rate, block, 4 * n);

    DubgedriftedProcessor s;
    s.loadPreset(a, "Test");
    prepare(s, rate, block);
    Out out;
    render(s, out, before, block);
    const auto serial = s.beginPresetSwitchForTest(); // Anfrage gesehen, Zustand noch nicht da
    render(s, out, 2 * n, block);                     // ausblenden, dann Halten
    CHECK(s.presetFadeActiveForTest());
    CHECK(s.engineForTest().seed() == 1111u);
    const auto t0 = static_cast<std::size_t>(before), un = static_cast<std::size_t>(n);
    int badOut = 0;
    for (std::size_t j = 0; j < un; ++j)
        badOut += approxEq(out.l[t0 + j], ra.l[t0 + j] * static_cast<float>(n - 1 - static_cast<int>(j)) / static_cast<float>(n)) ? 0 : 1;
    CHECK(badOut == 0);
    CHECK(peak(out.l, t0 + un, out.l.size()) == 0.0f); // Halten: exakt still
    CHECK(peak(out.r, t0 + un, out.r.size()) == 0.0f);

    s.finishPresetSwitchForTest(b, serial);
    const auto t1 = out.l.size(); // der Zustand gilt ab dem nächsten Blockanfang
    render(s, out, 2 * n, block);
    CHECK(s.engineForTest().seed() == 2222u);
    int badIn = 0;
    for (std::size_t m = 0; m < un; ++m)
        badIn += approxEq(out.l[t1 + m], rb.l[m] * static_cast<float>(m + 1) / static_cast<float>(n)) ? 0 : 1;
    CHECK(badIn == 0);
}

TEST_CASE("prepareToPlay during an unfinished preset load leaves the switch pending", "[processor][preset][fade]")
{
    Fixture fx;
    const double rate = 48000.0;
    const int block = 256;
    const Preset a = sound(1111, 900.0, 0.0), b = sound(2222, 2500.0, 7.0);
    const int n = static_cast<int>(std::lround(DubgedriftedProcessor::kPresetFadeSeconds * rate));
    const Out rb = reference(b, rate, block, 4 * n);

    DubgedriftedProcessor s;
    s.loadPreset(a, "Test");
    prepare(s, rate, block);
    Out out;
    render(s, out, 10 * block, block);
    const auto serial = s.beginPresetSwitchForTest();
    prepare(s, rate, block); // der Zustand ist noch nicht übergeben
    CHECK(s.presetFadeActiveForTest());
    render(s, out, block, block);
    CHECK(peak(out.l, out.l.size() - static_cast<std::size_t>(block), out.l.size()) == 0.0f); // still bis der Zustand da ist
    s.finishPresetSwitchForTest(b, serial);
    const auto t1 = out.l.size();
    render(s, out, 2 * n, block);
    CHECK(s.engineForTest().seed() == 2222u);
    CHECK_FALSE(s.presetFadeActiveForTest());
    int badIn = 0;
    for (std::size_t m = 0; m < static_cast<std::size_t>(n); ++m)
        badIn += approxEq(out.l[t1 + m], rb.l[m] * static_cast<float>(m + 1) / static_cast<float>(n)) ? 0 : 1;
    CHECK(badIn == 0);
}
