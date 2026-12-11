// Edit view: effect list (drag/drop, permutation, selection), oscillator strips and the mod scope.
#include <cmath>
#include <optional>
#include <catch2/catch_approx.hpp>
#include <limits>
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/EditView.h"
#include "plugin/ui/FxList.h"
#include "plugin/ui/ModScope.h"
#include "plugin/ui/OscPanel.h"

using namespace dd;

namespace {
// Centre of the grip of the row at a position (local pixels).
juce::Point<float> gripOf(const ui::FxList& l, int position)
{
    return l.handleBounds(position).getCentre().toFloat();
}
juce::Point<float> bodyOf(const ui::FxList& l, int position)
{
    return l.rowBounds(position).getCentre().toFloat().translated(-20.0f, 0.0f);
}
float getParam(juce::AudioProcessorValueTreeState& a, const juce::String& id)
{
    return a.getRawParameterValue(id)->load();
}
void setParam(juce::AudioProcessorValueTreeState& a, const juce::String& id, float plain)
{
    auto* p = a.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(plain));
}
} // namespace

TEST_CASE("fx list drag changes order only on drop", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::FxList list;
    list.setSize(200, 4 * 28);
    int calls = 0;
    FxOrder got{};
    list.onOrderChanged = [&](const FxOrder& o) { ++calls; got = o; };
    list.setContext(defaultFxOrder(), std::nullopt, {});

    list.pressAt(gripOf(list, 0));
    list.dragTo(gripOf(list, 2).translated(0.0f, 10.0f));
    list.dragTo(gripOf(list, 3).translated(0.0f, 10.0f));
    CHECK(list.isDragging());
    CHECK(calls == 0);
    CHECK(list.order() == defaultFxOrder());
    CHECK(list.insertionSlot() == 4);

    list.release();
    CHECK(calls == 1);
    CHECK_FALSE(list.isDragging());
    const FxOrder expected{FxBlock::Texture, FxBlock::Delay, FxBlock::Space, FxBlock::Filter};
    CHECK(got == expected);
    CHECK(list.order() == expected);

    // A press and release without movement changes nothing.
    list.pressAt(gripOf(list, 1));
    list.release();
    CHECK(calls == 1);
}

TEST_CASE("dropping a row yields a valid permutation", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::FxList list;
    list.setSize(200, 4 * 28);
    list.setContext(defaultFxOrder(), std::nullopt, {});
    int calls = 0;
    list.onOrderChanged = [&](const FxOrder& o) {
        ++calls;
        CHECK(isValidFxOrder(o));
    };
    for (int from = 0; from < 4; ++from)
        for (int to = 0; to < 4; ++to)
        {
            list.pressAt(gripOf(list, from));
            list.dragTo(gripOf(list, to).translated(0.0f, to >= from ? 12.0f : -12.0f));
            list.release();
            CHECK(isValidFxOrder(list.order()));
        }
    CHECK(calls > 0);

    // Drops far outside the list still end in a valid order.
    list.pressAt(gripOf(list, 1));
    list.dragTo({10.0f, 5000.0f});
    list.release();
    CHECK(isValidFxOrder(list.order()));
    list.pressAt(gripOf(list, 2));
    list.dragTo({10.0f, -5000.0f});
    list.release();
    CHECK(isValidFxOrder(list.order()));
}

TEST_CASE("fx list works without selection", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::FxList list;
    list.setSize(200, 4 * 28);
    list.setContext(defaultFxOrder(), std::nullopt, {});
    CHECK_FALSE(list.selected().has_value());

    int order = 0, bypass = 0;
    std::optional<FxBlock> picked;
    list.onOrderChanged = [&](const FxOrder&) { ++order; };
    list.onSelected = [&](FxBlock b) { picked = b; };
    list.onBypass = [&](FxBlock b, bool on) {
        ++bypass;
        CHECK(b == FxBlock::Delay);
        CHECK(on);
    };

    // Dragging and bypass work with nothing selected, and neither selects.
    list.pressAt(gripOf(list, 3));
    list.dragTo(gripOf(list, 0).translated(0.0f, -10.0f));
    list.release();
    CHECK(order == 1);
    CHECK_FALSE(list.selected().has_value());
    CHECK(list.order()[0] == FxBlock::Space);

    list.pressAt(list.bypassBounds(FxBlock::Delay).getCentre().toFloat());
    list.release();
    CHECK(bypass == 1);
    CHECK(list.isBypassed(FxBlock::Delay));
    CHECK_FALSE(list.selected().has_value());

    // A click on the body selects.
    list.pressAt(bodyOf(list, 1));
    list.release();
    REQUIRE(picked.has_value());
    CHECK(list.selected() == picked);
}

TEST_CASE("osc mode buttons write the parameter", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    auto& apvts = proc.parameters();
    ui::OscPanel panel(apvts);
    panel.setSize(900, 280);

    for (int osc = 0; osc < 4; ++osc)
    {
        const juce::String id = "dd.osc" + juce::String(osc + 1) + ".mode";
        for (int mode : {1, 2, 0})
        {
            panel.modeButton(osc, mode).onClick();
            CHECK(getParam(apvts, id) == static_cast<float>(mode));
            panel.refresh();
            for (int m = 0; m < 3; ++m)
                CHECK(panel.modeButton(osc, m).getToggleState() == (m == mode));
        }
    }
    // Changing the parameter from outside is shown by the buttons.
    setParam(apvts, "dd.osc2.mode", 2.0f);
    panel.refresh();
    CHECK(panel.modeButton(1, 2).getToggleState());
    CHECK_FALSE(panel.modeButton(1, 0).getToggleState());
}

TEST_CASE("pitch label shows note name for the root", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    CHECK(ui::OscPanel::noteName(48) == "C3");
    CHECK(ui::OscPanel::noteName(49) == "C#3");
    CHECK(ui::OscPanel::noteName(60) == "C4");
    CHECK(ui::OscPanel::noteName(0) == "C-1");

    DubgedriftedProcessor proc;
    auto& apvts = proc.parameters();
    ui::OscPanel panel(apvts);
    panel.setSize(900, 280);

    setParam(apvts, "dd.global.root", 48.0f);
    setParam(apvts, "dd.osc1.semitones", 0.0f);
    setParam(apvts, "dd.osc1.cents", 0.0f);
    panel.refresh();
    CHECK(panel.noteText(0) == "C3");
    CHECK(panel.pitchText(0).contains("+0 st"));

    setParam(apvts, "dd.osc1.semitones", 1.0f);
    panel.refresh();
    CHECK(panel.noteText(0) == "C#3");
    CHECK(panel.pitchText(0).contains("+1 st"));

    setParam(apvts, "dd.osc1.cents", -25.0f);
    panel.refresh();
    CHECK(panel.noteText(0) == "C#3");
    CHECK(panel.pitchText(0).contains("-25 ct"));

    // Root shifts the name, and the pitch stays within the note range.
    setParam(apvts, "dd.global.root", 60.0f);
    panel.refresh();
    CHECK(panel.noteText(0) == "C#4");
    setParam(apvts, "dd.osc1.semitones", -48.0f);
    setParam(apvts, "dd.global.root", 10.0f);
    panel.refresh();
    CHECK(panel.noteText(0) == "-");  // below the MIDI range

    // The played note shows for MIDI/BOTH only.
    setParam(apvts, "dd.global.root", 48.0f);
    setParam(apvts, "dd.osc1.semitones", 0.0f);
    setParam(apvts, "dd.osc1.mode", 1.0f);
    panel.setPlayedNote(0, 64);
    panel.refresh();
    CHECK(panel.playedText(0) == "E4");
    setParam(apvts, "dd.osc1.mode", 0.0f);
    panel.refresh();
    CHECK(panel.playedText(0).isEmpty());
}

TEST_CASE("scope draws without data and with nan input", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::ModScope scope;
    scope.setSize(240, 90);
    juce::Image img(juce::Image::ARGB, 240, 90, true);
    {
        juce::Graphics g(img);
        scope.paintEntireComponent(g, false);  // no data
    }
    CHECK(scope.sampleCount() == 0);

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    scope.push(0.5f);
    scope.push(nan);
    scope.push(inf);
    scope.push(-inf);
    scope.push(1e30f);
    for (int i = 0; i < 1000; ++i)
        scope.push(std::sin(static_cast<float>(i) * 0.1f));
    CHECK(scope.sampleCount() <= scope.capacity());
    CHECK(std::isfinite(scope.lastValue()));
    for (float v : scope.snapshot())
        CHECK(std::isfinite(v));
    {
        juce::Graphics g(img);
        scope.paintEntireComponent(g, false);
    }
    scope.setPeriodSeconds(std::numeric_limits<double>::quiet_NaN());
    scope.setPhase(nan);
    scope.setSize(0, 0);
    {
        juce::Image tiny(juce::Image::ARGB, 1, 1, true);
        juce::Graphics g(tiny);
        scope.paintEntireComponent(g, false);
    }
    SUCCEED();
}

TEST_CASE("scope switches to position dot above 30 s period", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::ModScope scope;
    scope.setSize(240, 90);
    scope.setPeriodSeconds(1.0);
    CHECK_FALSE(scope.usesPositionDot());
    scope.setPeriodSeconds(30.0);
    CHECK_FALSE(scope.usesPositionDot());
    scope.setPeriodSeconds(30.5);
    CHECK(scope.usesPositionDot());
    scope.setPeriodSeconds(600.0);
    CHECK(scope.usesPositionDot());

    // The dot sits on the curve at the phase and wraps.
    scope.setPhase(0.25f);
    const auto p = scope.dotPosition();
    CHECK(p.x == Catch::Approx(0.25f * 240.0f).margin(3.0f));
    CHECK(p.y >= 0.0f);
    CHECK(p.y <= 90.0f);
    scope.setPhase(1.25f);
    CHECK(scope.dotPosition().x == Catch::Approx(p.x).margin(0.01f));

    juce::Image img(juce::Image::ARGB, 240, 90, true);
    juce::Graphics g(img);
    scope.paintEntireComponent(g, false);

    scope.setPeriodSeconds(2.0);
    CHECK_FALSE(scope.usesPositionDot());
}

TEST_CASE("edit view writes order and bypass to the plugin state", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    ui::EditView view(proc);
    view.setSize(1184, 744);
    auto& list = view.fxList();
    CHECK(view.fxPanel().shownBlock() == std::nullopt);

    list.pressAt(gripOf(list, 0));
    list.dragTo(gripOf(list, 3).translated(0.0f, 10.0f));
    CHECK(proc.getPluginState().order == defaultFxOrder());
    list.release();
    CHECK(proc.getPluginState().order == FxOrder{FxBlock::Texture, FxBlock::Delay, FxBlock::Space, FxBlock::Filter});

    list.pressAt(list.bypassBounds(FxBlock::Space).getCentre().toFloat());
    CHECK(proc.getPluginState().bypass[static_cast<std::size_t>(FxBlock::Space)]);

    list.pressAt(bodyOf(list, 0));
    CHECK(view.fxPanel().shownBlock() == FxBlock::Texture);

    // The timer step keeps the list in step with state loaded from outside.
    auto s = proc.getPluginState();
    s.order = defaultFxOrder();
    proc.setPluginState(s);
    view.tick();
    CHECK(list.order() == defaultFxOrder());
}
