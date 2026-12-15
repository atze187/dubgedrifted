// Host-Parameter: feste IDs, Tab-A-Amounts, Standardwerte, Abbildung auf EngineParams.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine/EngineParams.h"
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ParameterLayout.h"
#include "plugin/PluginState.h"
#include "tests/plugin/PluginTestUtil.h"

using namespace dd;
using Catch::Approx;

namespace {

// Festgeschriebene Liste (Reihenfolge = Host-Reihenfolge). Nie ändern, nur anhängen.
const std::vector<const char*> kPinnedIds = {
    "dd.osc1.wave", "dd.osc1.shape", "dd.osc1.mode", "dd.osc1.semitones", "dd.osc1.cents",
    "dd.osc1.level", "dd.osc1.pan", "dd.osc1.mute", "dd.osc1.width",
    "dd.osc2.wave", "dd.osc2.shape", "dd.osc2.mode", "dd.osc2.semitones", "dd.osc2.cents",
    "dd.osc2.level", "dd.osc2.pan", "dd.osc2.mute", "dd.osc2.width",
    "dd.osc3.wave", "dd.osc3.shape", "dd.osc3.mode", "dd.osc3.semitones", "dd.osc3.cents",
    "dd.osc3.level", "dd.osc3.pan", "dd.osc3.mute", "dd.osc3.width",
    "dd.osc4.wave", "dd.osc4.shape", "dd.osc4.mode", "dd.osc4.semitones", "dd.osc4.cents",
    "dd.osc4.level", "dd.osc4.pan", "dd.osc4.mute", "dd.osc4.width",
    "dd.global.root",
    "dd.env.attack", "dd.env.hold", "dd.env.decay", "dd.env.sustain", "dd.env.release",
    "dd.lfo1.shape", "dd.lfo1.rate", "dd.lfo1.sync", "dd.lfo1.division", "dd.lfo1.depth", "dd.lfo1.phase",
    "dd.lfo1.retrigger", "dd.lfo1.hostLock", "dd.lfo1.rateDrift", "dd.lfo1.depthDrift", "dd.lfo1.shapeDrift",
    "dd.lfo2.shape", "dd.lfo2.rate", "dd.lfo2.sync", "dd.lfo2.division", "dd.lfo2.depth", "dd.lfo2.phase",
    "dd.lfo2.retrigger", "dd.lfo2.hostLock", "dd.lfo2.rateDrift", "dd.lfo2.depthDrift", "dd.lfo2.shapeDrift",
    "dd.lfo3.shape", "dd.lfo3.rate", "dd.lfo3.sync", "dd.lfo3.division", "dd.lfo3.depth", "dd.lfo3.phase",
    "dd.lfo3.retrigger", "dd.lfo3.hostLock", "dd.lfo3.rateDrift", "dd.lfo3.depthDrift", "dd.lfo3.shapeDrift",
    "dd.lfo4.shape", "dd.lfo4.rate", "dd.lfo4.sync", "dd.lfo4.division", "dd.lfo4.depth", "dd.lfo4.phase",
    "dd.lfo4.retrigger", "dd.lfo4.hostLock", "dd.lfo4.rateDrift", "dd.lfo4.depthDrift", "dd.lfo4.shapeDrift",
    "dd.drift1.rate", "dd.drift1.range", "dd.drift1.smoothing",
    "dd.drift2.rate", "dd.drift2.range", "dd.drift2.smoothing",
    "dd.drift3.rate", "dd.drift3.range", "dd.drift3.smoothing",
    "dd.drift4.rate", "dd.drift4.range", "dd.drift4.smoothing",
    "dd.random1.mode", "dd.random1.rate", "dd.random1.sync", "dd.random1.division", "dd.random1.slewTime",
    "dd.random1.noteTrigger",
    "dd.random2.mode", "dd.random2.rate", "dd.random2.sync", "dd.random2.division", "dd.random2.slewTime",
    "dd.random2.noteTrigger",
    "dd.filter.cutoff", "dd.filter.resonance", "dd.filter.type", "dd.filter.drive", "dd.filter.mix",
    "dd.texture.saturation", "dd.texture.resonatorFreq", "dd.texture.resonatorFeedback", "dd.texture.bitDepth",
    "dd.texture.crushRate", "dd.texture.crushMix", "dd.texture.mix",
    "dd.delay.time", "dd.delay.sync", "dd.delay.division", "dd.delay.feedback", "dd.delay.tone", "dd.delay.wow",
    "dd.delay.mix",
    "dd.reverb.size", "dd.reverb.decay", "dd.reverb.damping", "dd.reverb.mix", "dd.reverb.freeze",
    "dd.shimmer.amount", "dd.shimmer.mix", "dd.shimmer.feedback", "dd.shimmer.pitch", "dd.shimmer.diffusion",
    "dd.shimmer.tone",
    "dd.output.pan", "dd.output.width", "dd.output.volume",
    "dd.mod.slot1.amount", "dd.mod.slot2.amount", "dd.mod.slot3.amount", "dd.mod.slot4.amount",
    "dd.mod.slot5.amount", "dd.mod.slot6.amount", "dd.mod.slot7.amount", "dd.mod.slot8.amount",
};

struct ProcFixture
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
};

} // namespace

TEST_CASE("every parameter id is unique and stable", "[parameters]")
{
    ProcFixture f;
    const auto& params = f.proc.getParameters();
    REQUIRE(params.size() == static_cast<int>(kPinnedIds.size()));
    REQUIRE(parameterIds().size() == kPinnedIds.size());

    std::set<juce::String> seen, names;
    for (int i = 0; i < params.size(); ++i)
    {
        auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(params[i]);
        REQUIRE(withId != nullptr);
        INFO("index " << i);
        CHECK(withId->getParameterID() == juce::String(kPinnedIds[static_cast<std::size_t>(i)]));
        CHECK(parameterIds()[static_cast<std::size_t>(i)] == juce::String(kPinnedIds[static_cast<std::size_t>(i)]));
        CHECK(withId->getVersionHint() == kParameterVersion);
        CHECK(withId->isAutomatable());
        CHECK(withId->getName(64).isNotEmpty());
        CHECK(seen.insert(withId->getParameterID()).second);
        CHECK(names.insert(withId->getName(64)).second);
    }
}

TEST_CASE("slot amounts 1 to 8 are automatable, 9 to 32 are not", "[parameters]")
{
    ProcFixture f;
    auto& apvts = f.proc.parameters();
    for (int s = 1; s <= 8; ++s)
    {
        const juce::String id = "dd.mod.slot" + juce::String(s) + ".amount";
        CHECK(slotAmountId(s - 1) == id);
        auto* p = apvts.getParameter(id);
        REQUIRE(p != nullptr);
        CHECK(p->isAutomatable());
        CHECK(p->getNormalisableRange().start == -1.0f);
        CHECK(p->getNormalisableRange().end == 1.0f);
        CHECK(p->convertFrom0to1(p->getDefaultValue()) == 0.0f);
    }
    for (int s = 9; s <= 32; ++s)
        CHECK(apvts.getParameter("dd.mod.slot" + juce::String(s) + ".amount") == nullptr);
    for (const auto& id : parameterIds())
    {
        // keine weiteren Matrix-Inhalte als Parameter
        CHECK_FALSE(id.contains("source"));
        CHECK_FALSE(id.contains("target"));
        CHECK_FALSE(id.contains("seed"));
        CHECK_FALSE(id.contains("order"));
        CHECK_FALSE(id.contains("bypass"));
    }

    // Amounts 1..8 kommen aus den Parametern, 9..32 aus dem Zustand
    PluginState s;
    for (int i = 0; i < kNumSlots; ++i)
        s.slots[static_cast<std::size_t>(i)].amount = 0.25f;
    ddtest::setParam(apvts, slotAmountId(2), -0.5f);
    const EngineParams p = buildEngineParams(apvts, s);
    CHECK(p.slots[2].amount == Approx(-0.5f));
    CHECK(p.slots[0].amount == 0.0f);
    CHECK(p.slots[7].amount == 0.0f);
    CHECK(p.slots[8].amount == 0.25f);
    CHECK(p.slots[31].amount == 0.25f);
}

TEST_CASE("default parameters reproduce the engine defaults", "[parameters]")
{
    ProcFixture f;
    const EngineParams p = buildEngineParams(f.proc.parameters(), PluginState{});
    const EngineParams d{};
    for (std::size_t i = 0; i < 4; ++i)
    {
        CHECK(p.osc[i].wave == d.osc[i].wave);
        CHECK(p.osc[i].shape == Approx(d.osc[i].shape).margin(1e-4));
        CHECK(p.osc[i].mode == d.osc[i].mode);
        CHECK(p.osc[i].semitones == Approx(d.osc[i].semitones).margin(1e-4));
        CHECK(p.osc[i].cents == Approx(d.osc[i].cents).margin(1e-4));
        CHECK(p.osc[i].level == Approx(d.osc[i].level).margin(1e-4));
        CHECK(p.osc[i].pan == Approx(d.osc[i].pan).margin(1e-4));
        CHECK(p.osc[i].mute == d.osc[i].mute);
        CHECK(p.osc[i].phaseOffset == Approx(d.osc[i].phaseOffset).margin(1e-4));
        CHECK(p.lfo[i].shape == d.lfo[i].shape);
        CHECK(p.lfo[i].rateHz == Approx(d.lfo[i].rateHz).margin(1e-4));
        CHECK(p.lfo[i].tempoSync == d.lfo[i].tempoSync);
        CHECK(p.lfo[i].division.index == d.lfo[i].division.index);
        CHECK(p.lfo[i].depth == Approx(d.lfo[i].depth).margin(1e-4));
        CHECK(p.lfo[i].hostLock == d.lfo[i].hostLock);
        CHECK(p.drift[i].rateHz == Approx(d.drift[i].rateHz).margin(1e-4));
        CHECK(p.drift[i].range == Approx(d.drift[i].range).margin(1e-4));
    }
    for (std::size_t i = 0; i < 2; ++i)
    {
        CHECK(p.random[i].slew == d.random[i].slew);
        CHECK(p.random[i].rateHz == Approx(d.random[i].rateHz).margin(1e-4));
        CHECK(p.random[i].division.index == d.random[i].division.index);
        CHECK(p.random[i].slewTime == Approx(d.random[i].slewTime).margin(1e-4));
    }
    CHECK(p.root == Approx(d.root).margin(1e-4));
    CHECK(p.env.attack == Approx(d.env.attack).margin(1e-4));
    CHECK(p.env.sustain == Approx(d.env.sustain).margin(1e-4));
    CHECK(p.env.release == Approx(d.env.release).margin(1e-4));
    CHECK(p.filter.cutoffHz == Approx(d.filter.cutoffHz).margin(1e-4));
    CHECK(p.filter.mix == Approx(d.filter.mix).margin(1e-4));
    CHECK(p.texture.bitDepth == Approx(d.texture.bitDepth).margin(1e-4));
    CHECK(p.texture.resonatorFreqHz == Approx(d.texture.resonatorFreqHz).margin(1e-4));
    CHECK(p.delay.timeSeconds == Approx(d.delay.timeSeconds).margin(1e-4));
    CHECK(p.delay.feedback == Approx(d.delay.feedback).margin(1e-4));
    CHECK(p.delay.wetDry == Approx(d.delay.wetDry).margin(1e-4));
    CHECK(p.reverb.decay == Approx(d.reverb.decay).margin(1e-4));
    CHECK(p.reverb.mix == Approx(d.reverb.mix).margin(1e-4));
    CHECK(p.freeze == d.freeze);
    CHECK(p.shimmer.semitones == Approx(d.shimmer.semitones).margin(1e-4));
    CHECK(p.shimmer.toneHz == Approx(d.shimmer.toneHz).margin(1e-4));
    CHECK(p.output.width == Approx(d.output.width).margin(1e-4));
    CHECK(p.output.volumeDb == Approx(d.output.volumeDb).margin(1e-4));
    CHECK(p.order == d.order);
    CHECK(p.seed == d.seed);
}

TEST_CASE("parameters map onto the engine params", "[parameters]")
{
    ProcFixture f;
    auto& apvts = f.proc.parameters();
    ddtest::setParam(apvts, "dd.osc2.wave", 4.0f);    // Noise
    ddtest::setParam(apvts, "dd.osc3.mode", 2.0f);    // Both
    ddtest::setParam(apvts, "dd.osc4.mute", 1.0f);
    ddtest::setParam(apvts, "dd.lfo2.shape", 6.0f);   // Sample & Hold
    ddtest::setParam(apvts, "dd.lfo2.division", 15.0f);
    ddtest::setParam(apvts, "dd.random2.mode", 1.0f); // Slew
    ddtest::setParam(apvts, "dd.filter.cutoff", 1000.0f);
    ddtest::setParam(apvts, "dd.output.volume", -6.0f);
    ddtest::setParam(apvts, "dd.reverb.freeze", 1.0f);

    PluginState s;
    s.seed = 77;
    s.order = {FxBlock::Space, FxBlock::Delay, FxBlock::Texture, FxBlock::Filter};
    s.bypass = {true, false, true, false};
    s.groupOn = {true, false, true, false};
    s.ccAssignments = {74, 0, 0, 0, 0, 0, 0, 11};
    s.slots[12].source = Source::Lfo3;
    s.slots[12].target = Target::FilterCutoff;
    s.slots[12].on = true;

    const EngineParams p = buildEngineParams(apvts, s);
    CHECK(p.osc[1].wave == Waveform::Noise);
    CHECK(p.osc[2].mode == OscMode::Both);
    CHECK(p.osc[3].mute);
    CHECK(p.lfo[1].shape == LfoShape::SampleHold);
    CHECK(p.lfo[1].division.index == 15);
    CHECK(p.random[1].slew);
    CHECK(p.filter.cutoffHz == Approx(1000.0f).margin(0.01));
    CHECK(p.output.volumeDb == Approx(-6.0f).margin(1e-4));
    CHECK(p.freeze);
    CHECK(p.seed == 77u);
    CHECK(p.order == s.order);
    CHECK(p.bypass == s.bypass);
    CHECK(p.groupOn == s.groupOn);
    CHECK(p.ccAssign == s.ccAssignments);
    CHECK(p.slots[12].source == Source::Lfo3);
    CHECK(p.slots[12].target == Target::FilterCutoff);
    CHECK(p.slots[12].on);
}

TEST_CASE("parameter ranges and units are sensible", "[parameters]")
{
    ProcFixture f;
    auto& apvts = f.proc.parameters();
    auto* cutoff = apvts.getParameter("dd.filter.cutoff");
    REQUIRE(cutoff != nullptr);
    CHECK(cutoff->getNormalisableRange().start == 20.0f);
    CHECK(cutoff->getNormalisableRange().end == 20000.0f);
    CHECK(cutoff->getLabel() == "Hz");
    auto* vol = apvts.getParameter("dd.output.volume");
    REQUIRE(vol != nullptr);
    CHECK(vol->getLabel() == "dB");
    CHECK(vol->getNormalisableRange().start == -60.0f);
    CHECK(vol->getNormalisableRange().end == 12.0f);
    auto* wave = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter("dd.osc1.wave"));
    REQUIRE(wave != nullptr);
    CHECK(wave->choices == juce::StringArray{"Sine", "Triangle", "Saw", "Square", "Noise"});
    auto* div = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter("dd.lfo1.division"));
    REQUIRE(div != nullptr);
    CHECK(div->choices.size() == syncDivisionCount());
    CHECK(dynamic_cast<juce::AudioParameterBool*>(apvts.getParameter("dd.lfo1.hostLock")) != nullptr);
}
