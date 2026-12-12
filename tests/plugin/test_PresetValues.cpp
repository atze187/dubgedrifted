// capturePreset / applyPresetValues: der Klang eines Prozessors als Preset und zurück.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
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

// Feste Notenfolge: zwei Noten, ein CC, Note-Offs.
Rendered render(DubgedriftedProcessor& p, int blocks = 24)
{
    Rendered out;
    juce::AudioBuffer<float> buf(2, kBlock);
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, 57, 0.8f), 17);
        if (b == 2)
            midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.6f), 200);
        if (b == 4)
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 100), 300);
        if (b == 10)
            midi.addEvent(juce::MidiMessage::noteOff(1, 57, 0.5f), 5);
        if (b == 14)
            midi.addEvent(juce::MidiMessage::noteOff(1, 64, 0.5f), 9);
        buf.clear();
        p.processBlock(buf, midi);
        out.append(buf);
    }
    return out;
}

bool sameAudio(const Rendered& a, const Rendered& b) { return a.l.size() == b.l.size() && a.l == b.l && a.r == b.r; }

// Ein Klang mit Parametern aus mehreren Gruppen, Slot-Amounts 1..8 und einem Zustand.
PluginState soundState()
{
    PluginState s;
    s.seed = 4242;
    s.order = {FxBlock::Delay, FxBlock::Filter, FxBlock::Space, FxBlock::Texture};
    s.bypass = {false, false, false, true};
    s.ccAssignments = {74, 0, 0, 0, 0, 0, 0, 0};
    s.groupNames = {"Pads", "B", "C", "D"};
    s.slots[0] = {true, Source::Drift1, Target::Osc1Pitch, 0.0f, Source::None, false};
    s.slots[1] = {true, Source::Lfo1, Target::FilterCutoff, 0.0f, Source::None, true};
    s.slots[9] = {true, Source::Random1, Target::FilterCutoff, -0.6f, Source::None, true};
    s.slots[10] = {true, Source::Cc1, Target::Osc2Level, 0.5f, Source::None, false};
    return s;
}

void configure(DubgedriftedProcessor& p)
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
    setParam(a, "dd.reverb.freeze", 0.0f);
    setParam(a, "dd.shimmer.mix", 0.25f);
    setParam(a, "dd.drift1.rate", 5.0f);
    setParam(a, "dd.lfo1.rate", 3.0f);
    setParam(a, "dd.lfo1.sync", 0.0f);
    setParam(a, "dd.output.volume", -6.0f);
    setParam(a, slotAmountId(0), 0.4f);
    setParam(a, slotAmountId(1), -0.7f);
    p.setPluginState(soundState());
}

double rawValue(DubgedriftedProcessor& p, const juce::String& id)
{
    return static_cast<double>(p.parameters().getRawParameterValue(id)->load());
}

} // namespace

TEST_CASE("capture and apply reproduce identical rendered audio", "[preset][values]")
{
    Fixture fx;
    DubgedriftedProcessor source;
    configure(source);
    prepare(source);
    const auto original = render(source);
    REQUIRE(original.allFinite());
    REQUIRE(original.rms() > 0.001);

    // Aufnehmen, über die Dateiform schicken (JSON), in einem frischen Prozessor anwenden.
    const auto preset = capturePreset(source.parameters(), source.getPluginState(), "Round Trip", Category::Drones,
                                      {"dark"}, "me", "desc");
    Bank bank;
    bank.presets.push_back(preset);
    const auto parsed = bankFromJson(bankToJson(bank));
    REQUIRE(parsed.bank.has_value());
    REQUIRE(parsed.bank->presets.size() == 1);
    const auto& loaded = parsed.bank->presets[0];
    CHECK(presetFingerprint(loaded) == presetFingerprint(preset));
    CHECK(loaded.category == Category::Drones);

    DubgedriftedProcessor target;
    applyPresetValues(target.parameters(), loaded);
    target.setPluginState(loaded.state);
    prepare(target);
    const auto copy = render(target);
    CHECK(sameAudio(original, copy)); // Bit für Bit

    // Ohne die Parameter klingt es anders: der Test prüft wirklich die Parameterwerte.
    DubgedriftedProcessor stateOnly;
    stateOnly.setPluginState(loaded.state);
    prepare(stateOnly);
    CHECK_FALSE(sameAudio(original, render(stateOnly)));
}

TEST_CASE("capture stores all parameters and a sanitised copy of the state", "[preset][values]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    configure(p);
    const auto preset = capturePreset(p.parameters(), p.getPluginState(), "  Cap\x01 ", Category::ShimmerSpaces,
                                      {"A", "a", "B"}, "me", "d");
    CHECK(preset.name == "Cap");
    CHECK(preset.category == Category::ShimmerSpaces);
    CHECK(preset.tags == juce::StringArray { "A", "B" });
    CHECK(preset.author == "me");

    auto* obj = preset.parameters.getDynamicObject();
    REQUIRE(obj != nullptr);
    CHECK(obj->getProperties().size() == static_cast<int>(parameterIds().size()));
    for (const auto& id : parameterIds())
        CHECK(obj->hasProperty(juce::Identifier(id)));
    CHECK(static_cast<double>(preset.parameters["dd.filter.cutoff"]) == Catch::Approx(2500.0).margin(0.01));
    CHECK(preset.parameters["dd.delay.sync"].isBool());
    CHECK(preset.state.seed == 4242);
    CHECK(preset.state.groupNames[0] == "Pads");
}

TEST_CASE("slots 1 to 8 amounts survive capture and apply via parameters", "[preset][values]")
{
    Fixture fx;
    DubgedriftedProcessor source;
    const float amounts[8] = {0.1f, -0.2f, 0.3f, -0.4f, 0.5f, -0.6f, 0.7f, -0.8f};
    for (int i = 0; i < 8; ++i)
        setParam(source.parameters(), slotAmountId(i), amounts[i]);
    // Der Zustand trägt veraltete Amounts: nicht maßgeblich.
    auto stale = soundState();
    for (int i = 0; i < 8; ++i)
        stale.slots[static_cast<std::size_t>(i)].amount = 0.9f;
    source.setPluginState(stale);

    const auto preset = capturePreset(source.parameters(), stale, "Slots", Category::Atmospheres, {}, "", "");
    for (int i = 0; i < 8; ++i)
    {
        INFO("slot " << i);
        const float fromParam = static_cast<float>(static_cast<double>(preset.parameters[juce::Identifier(slotAmountId(i))]));
        CHECK(fromParam == Catch::Approx(amounts[i]).margin(1e-6));
        CHECK(preset.state.slots[static_cast<std::size_t>(i)].amount == Catch::Approx(amounts[i]).margin(1e-6));
    }

    // Anwenden in einen frischen Prozessor: die Parameter gewinnen, auch wenn der Zustand etwas anderes trägt.
    DubgedriftedProcessor target;
    auto hostile = preset;
    for (int i = 0; i < 8; ++i)
        hostile.state.slots[static_cast<std::size_t>(i)].amount = -0.9f;
    applyPresetValues(target.parameters(), hostile);
    for (int i = 0; i < 8; ++i)
    {
        INFO("slot " << i);
        CHECK(rawValue(target, slotAmountId(i)) == Catch::Approx(amounts[i]).margin(1e-6));
    }
    // Der Amount einer Slot > 8 steht im Zustand und wandert nicht in die Parameter.
    CHECK(preset.parameters.getDynamicObject()->hasProperty("dd.mod.slot8.amount"));
    CHECK_FALSE(preset.parameters.getDynamicObject()->hasProperty("dd.mod.slot9.amount"));
}

TEST_CASE("applying unknown ids and non-finite values is harmless", "[preset][values][hardening]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    configure(p);
    const auto defaultOf = [&p](const char* id) {
        const auto* param = p.parameters().getParameter(id);
        return static_cast<double>(param->convertFrom0to1(param->getDefaultValue()));
    };
    REQUIRE(rawValue(p, "dd.filter.cutoff") != Catch::Approx(defaultOf("dd.filter.cutoff")));
    REQUIRE(rawValue(p, "dd.reverb.mix") != Catch::Approx(defaultOf("dd.reverb.mix")));
    REQUIRE(rawValue(p, "dd.output.volume") != Catch::Approx(defaultOf("dd.output.volume")));

    Preset hostile;
    auto params = parametersWith({}, "dd.does.not.exist", 1.0);
    params = parametersWith(params, "", 3.0);
    // parametersWith lässt nur Zahlen und bool zu; die feindlichen Werte kommen direkt in das Objekt.
    auto* obj = params.getDynamicObject();
    obj->setProperty("dd.filter.cutoff", std::numeric_limits<double>::quiet_NaN());
    obj->setProperty("dd.reverb.mix", std::numeric_limits<double>::infinity());
    obj->setProperty("dd.output.volume", "loud");
    obj->setProperty("dd.delay.mix", juce::var());
    obj->setProperty("dd.shimmer.mix", juce::var(juce::Array<juce::var> { 1, 2 }));
    obj->setProperty("dd.delay.feedback", 0.3);
    hostile.parameters = params;
    applyPresetValues(p.parameters(), hostile);
    // Ungültige Einträge (NaN, unendlich, Text, void, Array) setzen den Standardwert, unbekannte IDs
    // werden ignoriert, gültige gelten; nicht genannte Parameter gehen ebenfalls auf den Standard.
    for (const char* id : { "dd.filter.cutoff", "dd.reverb.mix", "dd.output.volume", "dd.delay.mix", "dd.shimmer.mix",
                            "dd.filter.resonance", "dd.osc2.wave" })
    {
        INFO(id);
        CHECK(rawValue(p, id) == Catch::Approx(defaultOf(id)).margin(1e-6));
    }
    CHECK(rawValue(p, "dd.delay.feedback") == Catch::Approx(0.3).margin(1e-6));
    CHECK(p.parameters().getParameter("dd.does.not.exist") == nullptr);

    // Ein void-Preset und ein Preset ohne Objekt setzen alles auf den Standard (vollständiger Schnappschuss).
    configure(p);
    applyPresetValues(p.parameters(), Preset {});
    CHECK(rawValue(p, "dd.filter.cutoff") == Catch::Approx(defaultOf("dd.filter.cutoff")).margin(1e-6));
    configure(p);
    Preset notAnObject;
    notAnObject.parameters = 5;
    applyPresetValues(p.parameters(), notAnObject);
    CHECK(rawValue(p, "dd.filter.cutoff") == Catch::Approx(defaultOf("dd.filter.cutoff")).margin(1e-6));

    // Werte außerhalb des Bereichs werden geklemmt; der Prozessor rendert danach sauber.
    Preset extreme;
    extreme.parameters = parametersWith({}, "dd.filter.cutoff", 1e30);
    extreme.parameters = parametersWith(extreme.parameters, "dd.reverb.mix", -5.0);
    extreme.parameters = parametersWith(extreme.parameters, "dd.output.volume", -1e30);
    extreme.parameters = parametersWith(extreme.parameters, "dd.delay.sync", true);
    applyPresetValues(p.parameters(), extreme);
    const auto* cutoff = p.parameters().getParameter("dd.filter.cutoff");
    CHECK(rawValue(p, "dd.filter.cutoff") == Catch::Approx(cutoff->getNormalisableRange().end));
    CHECK(rawValue(p, "dd.reverb.mix") == Catch::Approx(0.0));
    CHECK(rawValue(p, "dd.output.volume") == Catch::Approx(p.parameters().getParameter("dd.output.volume")->getNormalisableRange().start));
    CHECK(rawValue(p, "dd.delay.sync") == Catch::Approx(1.0));
    prepare(p);
    CHECK(render(p, 6).allFinite());
}
