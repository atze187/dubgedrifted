// applyPresetValues setzt jeden nicht (gültig) genannten Parameter auf seinen Standardwert (Review Runde 1).
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <limits>
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ParameterLayout.h"
#include "plugin/presets/BankFormat.h"
#include "plugin/presets/PresetValues.h"
#include "tests/plugin/PluginTestUtil.h"

using namespace dd;
using ddtest::Rendered;
using ddtest::setParam;

namespace {

constexpr double kSr = 48000.0;
constexpr int kBlock = 512;

struct Fixture
{
    juce::ScopedJuceInitialiser_GUI gui;
};

void prepare(DubgedriftedProcessor& p)
{
    p.setRateAndBufferSizeDetails(kSr, kBlock);
    p.prepareToPlay(kSr, kBlock);
}

Rendered render(DubgedriftedProcessor& p, int blocks = 16)
{
    Rendered out;
    juce::AudioBuffer<float> buf(2, kBlock);
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, 57, 0.8f), 17);
        if (b == 8)
            midi.addEvent(juce::MidiMessage::noteOff(1, 57, 0.5f), 5);
        buf.clear();
        p.processBlock(buf, midi);
        out.append(buf);
    }
    return out;
}

// Ein vollständiger Klang mit vielen abweichenden Parametern.
void configureFull(DubgedriftedProcessor& p)
{
    auto& a = p.parameters();
    for (int i = 1; i <= 4; ++i)
        setParam(a, "dd.osc" + juce::String(i) + ".mode", 1.0f);
    setParam(a, "dd.osc2.wave", 2.0f);
    setParam(a, "dd.filter.cutoff", 2500.0f);
    setParam(a, "dd.filter.resonance", 0.4f);
    setParam(a, "dd.delay.mix", 0.45f);
    setParam(a, "dd.delay.feedback", 0.5f);
    setParam(a, "dd.reverb.mix", 0.4f);
    setParam(a, "dd.shimmer.mix", 0.25f);
    setParam(a, "dd.output.volume", -6.0f);
    setParam(a, slotAmountId(0), 0.4f);
    setParam(a, slotAmountId(7), -0.7f);
}

double rawValue(DubgedriftedProcessor& p, const juce::String& id)
{
    return static_cast<double>(p.parameters().getRawParameterValue(id)->load());
}

// Ein lückenhaftes Preset: nur Oszillator-Modi und zwei Effektwerte.
Preset sparsePreset()
{
    Preset s;
    s.name = "Sparse";
    for (int i = 1; i <= 4; ++i)
        s.parameters = parametersWith(s.parameters, "dd.osc" + juce::String(i) + ".mode", 1.0);
    s.parameters = parametersWith(s.parameters, "dd.filter.cutoff", 1200.0);
    s.parameters = parametersWith(s.parameters, "dd.reverb.mix", 0.6);
    return s;
}

// exact = bitgleich (beide über applyPresetValues gesetzt); sonst bis auf die Float-Rundung des normierten Standardwerts.
void expectSameParameters(DubgedriftedProcessor& a, DubgedriftedProcessor& b, bool exact = true)
{
    for (const auto& id : parameterIds())
    {
        INFO("parameter " << id);
        if (exact)
            CHECK(rawValue(a, id) == rawValue(b, id));
        else
            CHECK(rawValue(a, id) == Catch::Approx(rawValue(b, id)).epsilon(1e-5).margin(1e-6));
    }
}

} // namespace

TEST_CASE("sparse preset applied after a full one equals a fresh processor with that preset", "[preset][values][sparse]")
{
    Fixture fx;
    DubgedriftedProcessor loadedBefore;
    configureFull(loadedBefore);
    const auto full = capturePreset(loadedBefore.parameters(), loadedBefore.getPluginState(), "Full", Category::Drones, {}, "", "");
    const auto sparse = sparsePreset();

    // X: erst das volle Preset, dann das lückenhafte. Y: frisch, nur das lückenhafte.
    DubgedriftedProcessor x, y;
    applyPresetValues(x.parameters(), full);
    CHECK(rawValue(x, "dd.delay.mix") == Catch::Approx(0.45).margin(1e-6)); // das volle Preset wirkt
    applyPresetValues(x.parameters(), sparse);
    applyPresetValues(y.parameters(), sparse);
    expectSameParameters(x, y);
    CHECK(rawValue(x, "dd.filter.cutoff") == Catch::Approx(1200.0).margin(0.01));
    CHECK(rawValue(x, slotAmountId(0)) == 0.0); // Standard der Slot-Amounts

    x.setPluginState(PluginState {});
    y.setPluginState(PluginState {});
    prepare(x);
    prepare(y);
    const auto ax = render(x);
    const auto ay = render(y);
    REQUIRE(ax.allFinite());
    CHECK(ax.rms() > 0.001);
    CHECK(ax.l == ay.l);
    CHECK(ax.r == ay.r);
}

TEST_CASE("invalid entries reset the parameter to its default, unknown ids are ignored", "[preset][values][sparse][hardening]")
{
    Fixture fx;
    DubgedriftedProcessor p, fresh;
    configureFull(p);

    Preset hostile;
    auto* obj = new juce::DynamicObject();
    hostile.parameters = juce::var(obj);
    obj->setProperty("dd.filter.cutoff", std::numeric_limits<double>::quiet_NaN());
    obj->setProperty("dd.reverb.mix", std::numeric_limits<double>::infinity());
    obj->setProperty("dd.output.volume", "loud");
    obj->setProperty("dd.delay.mix", juce::var());
    obj->setProperty("dd.shimmer.mix", juce::var(juce::Array<juce::var> { 1, 2 }));
    obj->setProperty("dd.does.not.exist", 1.0);
    obj->setProperty(juce::Identifier(juce::String::repeatedString("x", 500)), 1.0);
    obj->setProperty("dd.osc1.mode", 1.0); // gültig: bleibt gesetzt
    applyPresetValues(p.parameters(), hostile);

    for (const auto* id : { "dd.filter.cutoff", "dd.reverb.mix", "dd.output.volume", "dd.delay.mix", "dd.shimmer.mix",
                            "dd.filter.resonance", "dd.osc2.wave" })
    {
        INFO("parameter " << id);
        CHECK(rawValue(p, id) == Catch::Approx(rawValue(fresh, id)).epsilon(1e-5)); // Standardwert (über normierten Wert, daher nicht bitgleich)
    }
    CHECK(rawValue(p, "dd.osc1.mode") == 1.0);
    CHECK(p.parameters().getParameter("dd.does.not.exist") == nullptr);

    // Ein void-Preset und ein Preset ohne Objekt setzen ebenfalls alles auf Standard (leeres Preset = Standardklang).
    configureFull(p);
    applyPresetValues(p.parameters(), Preset {});
    expectSameParameters(p, fresh, false);
    configureFull(p);
    Preset notAnObject;
    notAnObject.parameters = 5;
    applyPresetValues(p.parameters(), notAnObject);
    expectSameParameters(p, fresh, false);
}

TEST_CASE("out of range values are clamped, listed values still win", "[preset][values][sparse][hardening]")
{
    Fixture fx;
    DubgedriftedProcessor p, fresh;
    configureFull(p);
    Preset extreme;
    extreme.parameters = parametersWith({}, "dd.filter.cutoff", 1e30);
    extreme.parameters = parametersWith(extreme.parameters, "dd.reverb.mix", -5.0);
    extreme.parameters = parametersWith(extreme.parameters, "dd.output.volume", -1e30);
    extreme.parameters = parametersWith(extreme.parameters, "dd.delay.sync", true);
    applyPresetValues(p.parameters(), extreme);
    CHECK(rawValue(p, "dd.filter.cutoff") == Catch::Approx(p.parameters().getParameter("dd.filter.cutoff")->getNormalisableRange().end));
    CHECK(rawValue(p, "dd.reverb.mix") == Catch::Approx(0.0));
    CHECK(rawValue(p, "dd.output.volume") == Catch::Approx(p.parameters().getParameter("dd.output.volume")->getNormalisableRange().start));
    CHECK(rawValue(p, "dd.delay.sync") == Catch::Approx(1.0));
    CHECK(rawValue(p, "dd.delay.mix") == Catch::Approx(rawValue(fresh, "dd.delay.mix")).epsilon(1e-5)); // nicht genannt: Standard
    prepare(p);
    CHECK(render(p, 6).allFinite());
}
