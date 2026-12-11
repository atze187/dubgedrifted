// Modulated-value stripe: the target <-> parameter table, the engine meter per target and the slider hook.
#include <cmath>
#include <set>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/TargetParams.h"
#include "plugin/ui/EditView.h"
#include "plugin/ui/ParamControls.h"
#include "plugin/ui/PanelLook.h"

using namespace dd;

namespace {

void setParam(juce::AudioProcessorValueTreeState& a, const juce::String& id, float plain)
{
    auto* p = a.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(plain));
}

void runBlocks(DubgedriftedProcessor& proc, int blocks)
{
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < blocks; ++i)
    {
        buf.clear();
        proc.processBlock(buf, midi);
    }
}

juce::Image render(juce::Component& c)
{
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
    juce::Graphics g(img);
    c.paintEntireComponent(g, false);
    return img;
}

bool sameImage(const juce::Image& a, const juce::Image& b)
{
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return false;
    return true;
}

} // namespace

TEST_CASE("every target with a parameter maps back to the same parameter", "[ui][stripe]")
{
    DubgedriftedProcessor proc;
    auto& apvts = proc.parameters();
    std::set<juce::String> ids;
    for (int i = 0; i < static_cast<int>(Target::Count); ++i)
    {
        const auto t = static_cast<Target>(i);
        const juce::String id = targetParamId(t);
        INFO(targetName(t) << " -> " << id);
        REQUIRE(id.isNotEmpty());
        CHECK(apvts.getParameter(id) != nullptr);
        CHECK(paramIdTarget(id) == t);
        CHECK(ids.insert(id).second); // one-to-one
    }
    CHECK(targetParamId(Target::Count).isEmpty());

    // Parameters that no target modulates.
    for (const char* id : {"dd.osc1.wave", "dd.osc2.mode", "dd.osc3.mute", "dd.global.root", "dd.env.attack",
                           "dd.lfo1.shape", "dd.lfo2.sync", "dd.filter.type", "dd.delay.sync", "dd.reverb.freeze",
                           "dd.mod.slot1.amount", "dd.random1.rate", "dd.drift1.smoothing", "no.such.id"})
        CHECK_FALSE(paramIdTarget(id).has_value());
}

TEST_CASE("meter of an unmodulated target equals its parameter", "[ui][stripe]")
{
    // Catches a table entry that points at the wrong parameter: with an empty matrix the engine reports
    // the parameter value for each target, in the unit of the parameter.
    DubgedriftedProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    auto& apvts = proc.parameters();
    // Distinct non-default values so that two parameters with equal defaults cannot be swapped unnoticed.
    int k = 0;
    for (int i = 0; i < static_cast<int>(Target::Count); ++i)
    {
        auto* p = apvts.getParameter(targetParamId(static_cast<Target>(i)));
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(0.2f + 0.6f * static_cast<float>((k++ * 7) % 11) / 10.0f);
    }
    runBlocks(proc, 4);
    const auto m = proc.meterSnapshot();
    for (int i = 0; i < static_cast<int>(Target::Count); ++i)
    {
        const auto t = static_cast<Target>(i);
        const float plain = apvts.getRawParameterValue(targetParamId(t))->load();
        INFO(targetName(t) << " " << targetParamId(t));
        CHECK(m.targetMod[static_cast<std::size_t>(i)] == Catch::Approx(plain).epsilon(2.0e-3).margin(2.0e-3));
    }
}

TEST_CASE("param slider draws the stripe only for modulated targets", "[ui][stripe]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::PanelLook look;
    DubgedriftedProcessor proc;
    auto& apvts = proc.parameters();

    ui::ParamSlider cutoff(apvts, "dd.filter.cutoff", "Cutoff");
    cutoff.setLookAndFeel(&look);
    cutoff.setSize(240, 28);
    REQUIRE(cutoff.modTarget() == Target::FilterCutoff);
    const double base = cutoff.slider().getValue();
    const float modulated = static_cast<float>(base * 0.25); // two octaves down

    const auto plain = render(cutoff);
    CHECK_FALSE(cutoff.stripeVisible());

    // routed but equal to the set value: no stripe
    cutoff.setModulation(true, static_cast<float>(base));
    CHECK_FALSE(cutoff.stripeVisible());
    // modulated value but no live slot: no stripe
    cutoff.setModulation(false, modulated);
    CHECK_FALSE(cutoff.stripeVisible());
    CHECK(sameImage(plain, render(cutoff)));

    cutoff.setModulation(true, modulated);
    REQUIRE(cutoff.stripeVisible());
    CHECK(cutoff.stripeProportion()
          == Catch::Approx(static_cast<float>(cutoff.slider().valueToProportionOfLength(static_cast<double>(modulated)))));
    CHECK_FALSE(sameImage(plain, render(cutoff)));

    cutoff.setModulation(true, std::nanf(""));
    CHECK_FALSE(cutoff.stripeVisible());
    cutoff.setModulation(true, -1.0e9f); // beyond the range: clamped to the start
    REQUIRE(cutoff.stripeVisible());
    CHECK(cutoff.stripeProportion() == Catch::Approx(0.0f));
    cutoff.clearModulation();
    CHECK_FALSE(cutoff.stripeVisible());
    CHECK(sameImage(plain, render(cutoff)));

    // a parameter that no target modulates ignores the hook
    ui::ParamSlider type(apvts, "dd.filter.type", "Type");
    type.setLookAndFeel(&look);
    type.setSize(240, 28);
    CHECK_FALSE(type.modTarget().has_value());
    const auto typePlain = render(type);
    type.setModulation(true, 0.9f);
    CHECK_FALSE(type.stripeVisible());
    CHECK(sameImage(typePlain, render(type)));

    cutoff.setLookAndFeel(nullptr);
    type.setLookAndFeel(nullptr);
}

TEST_CASE("edit view feeds the stripe from the engine meter", "[ui][stripe]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    auto& apvts = proc.parameters();
    setParam(apvts, "dd.lfo1.rate", 8.0f);
    setParam(apvts, "dd.osc1.pan", 0.0f);

    auto s = proc.getPluginState();
    s.slots[8].on = true; // slot 9: not an automatable one
    s.slots[8].source = Source::Lfo1;
    s.slots[8].target = Target::Osc1Pan;
    s.slots[8].amount = 0.5f;
    proc.setPluginState(s);

    ui::EditView view(proc);
    view.setSize(1184, 744);
    runBlocks(proc, 30);
    view.tick();

    int seen = 0;
    ui::forEachParamSlider(view, [&](ui::ParamSlider& ps) {
        if (ps.paramId() == "dd.osc1.pan")
        {
            ++seen;
            CHECK(ps.stripeVisible());
        }
        else if (ps.paramId() == "dd.osc2.pan" || ps.paramId() == "dd.filter.cutoff")
            CHECK_FALSE(ps.stripeVisible()); // not routed
    });
    CHECK(seen == 1);

    // the slot goes away: the stripe too
    s.slots[8].on = false;
    proc.setPluginState(s);
    runBlocks(proc, 4);
    view.tick();
    ui::forEachParamSlider(view, [&](ui::ParamSlider& ps) { CHECK_FALSE(ps.stripeVisible()); });
}
