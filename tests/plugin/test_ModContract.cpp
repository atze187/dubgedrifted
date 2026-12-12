// Vertrag des gespeicherten Zustands: Quellen, Ziele und Choice-Listen werden als Ganzzahlen gespeichert
// (Host-Zustand, bank.json). Diese Tests benutzen WOERTLICHE Zahlen, nicht die Enum-Namen als Quelle der
// Wahrheit: wer die Enums einfuegt oder umordnet, laesst sie rot werden (APPEND-ONLY, siehe ModIds.h).
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_data_structures/juce_data_structures.h>
#include "engine/ModIds.h"
#include "engine/Sync.h"
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/PluginState.h"
#include "plugin/presets/BankFormat.h"

using namespace dd;

namespace {

juce::ValueTree literalSlot(int index, int source, int target, int amountMod)
{
    juce::ValueTree c("Slot");
    c.setProperty("index", index, nullptr);
    c.setProperty("on", true, nullptr);
    c.setProperty("source", source, nullptr);
    c.setProperty("target", target, nullptr);
    c.setProperty("amount", 0.5, nullptr);
    c.setProperty("amountMod", amountMod, nullptr);
    c.setProperty("bipolar", false, nullptr);
    return c;
}

juce::StringArray choicesOf(DubgedriftedProcessor& proc, const char* id)
{
    auto* p = dynamic_cast<juce::AudioParameterChoice*>(proc.parameters().getParameter(id));
    REQUIRE(p != nullptr);
    return p->choices;
}

} // namespace

TEST_CASE("modulation enum integers are pinned", "[contract]")
{
    CHECK(static_cast<int>(Source::Count) == 26);
    CHECK(static_cast<int>(Target::Count) == 73);
    CHECK(static_cast<int>(Target::FilterCutoff) == 24);
    CHECK(static_cast<int>(Target::OutputVolume) == 52);
    CHECK(static_cast<int>(Target::Lfo1Rate) == 53);
    CHECK(static_cast<int>(Target::Drift1Rate) == 65);
    CHECK(static_cast<int>(Target::Drift4Range) == 72);
}

TEST_CASE("a hand-written state with literal integers resolves to the expected sources and targets", "[contract][state]")
{
    juce::ValueTree t("DubgedriftedState");
    t.setProperty("version", 1, nullptr);
    t.appendChild(literalSlot(0, 9, 24, 0), nullptr);   // Random1 -> FilterCutoff
    t.appendChild(literalSlot(1, 17, 53, 0), nullptr);  // PitchBend -> Lfo1Rate
    t.appendChild(literalSlot(2, 1, 6, 11), nullptr);   // Lfo1 -> Osc2Pitch, amount mod Envelope
    t.appendChild(literalSlot(3, 25, 52, 5), nullptr);  // Cc8 -> OutputVolume, amount mod Drift1
    t.appendChild(literalSlot(4, 12, 72, 0), nullptr);  // Note -> Drift4Range

    const auto s = fromTree(t);
    REQUIRE(s.has_value());
    CHECK(s->slots[0].source == Source::Random1);
    CHECK(s->slots[0].target == Target::FilterCutoff);
    CHECK(s->slots[1].source == Source::PitchBend);
    CHECK(s->slots[1].target == Target::Lfo1Rate);
    CHECK(s->slots[2].source == Source::Lfo1);
    CHECK(s->slots[2].target == Target::Osc2Pitch);
    CHECK(s->slots[2].amountMod == Source::Envelope);
    CHECK(s->slots[3].source == Source::Cc8);
    CHECK(s->slots[3].target == Target::OutputVolume);
    CHECK(s->slots[3].amountMod == Source::Drift1);
    CHECK(s->slots[4].source == Source::Note);
    CHECK(s->slots[4].target == Target::Drift4Range);

    // und genau diese Zahlen werden wieder geschrieben
    const auto back = toTree(*s);
    int seen = 0;
    for (const auto& c : back)
        if (c.hasType("Slot") && static_cast<int>(c["index"]) == 1)
        {
            CHECK(static_cast<int>(c["source"]) == 17);
            CHECK(static_cast<int>(c["target"]) == 53);
            ++seen;
        }
    CHECK(seen == 1);
}

TEST_CASE("a hand-written bank json with literal integers resolves to the expected sources and targets", "[contract][bank]")
{
    const juce::String json = R"({
  "version": 1,
  "presets": [ {
    "name": "Pinned", "category": "drones", "tags": [], "author": "", "description": "",
    "parameters": {},
    "state": { "type": "DubgedriftedState", "props": { "version": 1, "seed": 7 }, "children": [
      { "type": "Slot", "props": { "index": 9, "on": true, "source": 12, "target": 55, "amount": 0.25, "amountMod": 16, "bipolar": true }, "children": [] },
      { "type": "Slot", "props": { "index": 10, "on": true, "source": 22, "target": 40, "amount": -0.5, "amountMod": 0, "bipolar": false }, "children": [] }
    ] }
  } ]
})";
    const auto r = bankFromJson(json);
    REQUIRE(r.bank.has_value());
    REQUIRE(r.bank->presets.size() == 1);
    const auto& st = r.bank->presets[0].state;
    CHECK(st.slots[9].source == Source::Note);
    CHECK(st.slots[9].target == Target::Lfo1Phase);
    CHECK(st.slots[9].amountMod == Source::ModWheel);
    CHECK(st.slots[10].source == Source::Cc5);
    CHECK(st.slots[10].target == Target::ReverbSize);
}

TEST_CASE("sync division list and choice parameter orders are pinned", "[contract][parameters]")
{
    CHECK(syncDivisionCount() == 36);
    CHECK(std::string(syncDivisionName(0)) == "1/32");
    CHECK(std::string(syncDivisionName(9)) == "1/4");
    CHECK(std::string(syncDivisionName(15)) == "1 Bar");
    CHECK(std::string(syncDivisionName(35)) == "64 Bars T");

    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    for (const char* id : {"dd.lfo1.division", "dd.lfo4.division", "dd.random1.division", "dd.random2.division", "dd.delay.division"})
    {
        INFO(id);
        const auto c = choicesOf(proc, id);
        REQUIRE(c.size() == 36);
        CHECK(c[0] == "1/32");
        CHECK(c[9] == "1/4");
        CHECK(c[15] == "1 Bar");
        CHECK(c[35] == "64 Bars T");
    }

    const auto wave = choicesOf(proc, "dd.osc1.wave");
    REQUIRE(wave.size() == 5);
    CHECK(wave[0] == "Sine");
    CHECK(wave[2] == "Saw");
    CHECK(wave[4] == "Noise");
    const auto mode = choicesOf(proc, "dd.osc3.mode");
    REQUIRE(mode.size() == 3);
    CHECK(mode[0] == "Auto");
    CHECK(mode[1] == "MIDI");
    CHECK(mode[2] == "Both");
    const auto shape = choicesOf(proc, "dd.lfo2.shape");
    REQUIRE(shape.size() == 7);
    CHECK(shape[0] == "Sine");
    CHECK(shape[2] == "Saw Up");
    CHECK(shape[4] == "Square");
    CHECK(shape[6] == "Sample & Hold");
    const auto rmode = choicesOf(proc, "dd.random1.mode");
    REQUIRE(rmode.size() == 2);
    CHECK(rmode[0] == "Sample & Hold");
    CHECK(rmode[1] == "Slew");
}
