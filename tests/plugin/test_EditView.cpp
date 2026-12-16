// Edit view: effect list (drag/drop, permutation, selection), oscillator strips and the mod scope.
#include <cmath>
#include <algorithm>
#include <optional>
#include <vector>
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

    // Drops a row from position `from` into the gap `slot` (0..4) and compares with the reference
    // model (erase + insert at the final position).
    auto run = [&](int from, int slot, int expectedTo) {
        list.setContext(defaultFxOrder(), std::nullopt, {});
        int calls = 0;
        FxOrder got{};
        list.onOrderChanged = [&](const FxOrder& o) { ++calls; got = o; };

        constexpr FxOrder defaults = defaultFxOrder(); // one object: begin() and end() must match
        std::vector<FxBlock> ref(defaults.begin(), defaults.end());
        const FxBlock moved = ref[static_cast<std::size_t>(from)];
        ref.erase(ref.begin() + from);
        ref.insert(ref.begin() + expectedTo, moved);
        FxOrder expected{};
        std::copy(ref.begin(), ref.end(), expected.begin());

        list.pressAt(gripOf(list, from));
        list.dragTo({10.0f, static_cast<float>(slot) * 28.0f});
        CHECK(calls == 0);
        CHECK(list.order() == defaultFxOrder());
        list.release();

        CHECK(isValidFxOrder(list.order()));
        CHECK(list.order() == expected);
        if (expected == defaultFxOrder())
            CHECK(calls == 0);
        else
        {
            CHECK(calls == 1);
            CHECK(got == expected);
        }
    };

    for (int from = 0; from < 4; ++from)
        for (int to = 0; to < 4; ++to)
        {
            INFO("from " << from << " to " << to);
            run(from, to > from ? to + 1 : to, to);
        }

    // Drops far outside the list: below the last row = end, above the first = start.
    run(1, 4, 3);
    list.setContext(defaultFxOrder(), std::nullopt, {});
    list.pressAt(gripOf(list, 2));
    list.dragTo({10.0f, 5000.0f});
    list.release();
    CHECK(list.order() == FxOrder{FxBlock::Filter, FxBlock::Texture, FxBlock::Space, FxBlock::Delay});
    list.setContext(defaultFxOrder(), std::nullopt, {});
    list.pressAt(gripOf(list, 2));
    list.dragTo({10.0f, -5000.0f});
    list.release();
    CHECK(list.order() == FxOrder{FxBlock::Delay, FxBlock::Filter, FxBlock::Texture, FxBlock::Space});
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
    CHECK(scope.snapshot().empty());

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    scope.push(0.5f);
    scope.push(nan);   // replaced by the last value
    scope.push(inf);
    scope.push(-inf);
    scope.push(1e30f); // finite but out of range: clamped
    CHECK(scope.snapshot() == std::vector<float>{0.5f, 0.5f, 0.5f, 0.5f, 1.0f});
    CHECK(scope.lastValue() == 1.0f);
    {
        juce::Graphics g(img);
        scope.paintEntireComponent(g, false);
    }

    // Non-finite as the very first value counts as 0.
    ui::ModScope fresh;
    fresh.push(nan);
    CHECK(fresh.snapshot() == std::vector<float>{0.0f});

    // Non-finite period and phase at a real size: no dot, no crash, finite dot position.
    scope.setPeriodSeconds(std::numeric_limits<double>::quiet_NaN());
    scope.setPhase(nan);
    scope.advance(nan);
    CHECK_FALSE(scope.usesPositionDot());
    CHECK(std::isfinite(scope.dotPosition().x));
    CHECK(std::isfinite(scope.dotPosition().y));
    {
        juce::Graphics g(img);
        scope.paintEntireComponent(g, false);
    }
    scope.setPeriodSeconds(100.0);  // dot mode with a non-finite phase
    scope.setPhase(inf);
    CHECK(scope.dotPosition().x == 0.0f);
    {
        juce::Graphics g(img);
        scope.paintEntireComponent(g, false);
    }
    scope.setPeriodSeconds(1.0);

    for (int i = 0; i < 1000; ++i)
        scope.push(std::sin(static_cast<float>(i) * 0.1f));
    CHECK(scope.sampleCount() == scope.capacity());
    for (float v : scope.snapshot())
        CHECK(std::isfinite(v));
    {
        juce::Graphics g(img);
        scope.paintEntireComponent(g, false);
    }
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
    CHECK(view.fxPanel().shownBlock() == FxBlock::Filter); // the first block is preselected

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

TEST_CASE("osc panel shows the played note from the engine meter", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    auto& apvts = proc.parameters();
    setParam(apvts, "dd.osc1.mode", 1.0f);  // MIDI
    setParam(apvts, "dd.osc2.mode", 2.0f);  // BOTH
    setParam(apvts, "dd.osc3.mode", 0.0f);  // AUTO
    ui::EditView view(proc);
    view.setSize(1184, 744);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    // The first note goes to osc 1 (MIDI), the second to osc 2 (BOTH); osc 3 is AUTO.
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 67, 0.8f), 1);
    for (int i = 0; i < 4; ++i)
    {
        buf.clear();
        proc.processBlock(buf, midi);
        midi.clear();
    }
    CHECK(proc.meterSnapshot().playedNote[0] == 64);
    CHECK(proc.meterSnapshot().playedNote[1] == 67);
    view.tick();
    CHECK(view.oscPanel().playedText(0) == "E4");
    CHECK(view.oscPanel().playedText(1) == "G4");
    CHECK(view.oscPanel().playedText(2).isEmpty());

    midi.addEvent(juce::MidiMessage::noteOff(1, 67), 0);
    for (int i = 0; i < 4; ++i)
    {
        buf.clear();
        proc.processBlock(buf, midi);
        midi.clear();
    }
    view.tick();
    CHECK(view.oscPanel().playedText(1).isEmpty());  // BOTH follows the held note, which is released
    CHECK(view.oscPanel().playedText(0) == "E4");    // MIDI stays on the last note in release
}

TEST_CASE("fx order and bypass setters do not reseed", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    setParam(proc.parameters(), "dd.osc1.mode", 1.0f);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    auto block = [&] { buf.clear(); proc.processBlock(buf, midi); midi.clear(); };
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
    block();
    block();
    REQUIRE(proc.meterSnapshot().playedNote[0] == 60);

    const FxOrder order{FxBlock::Space, FxBlock::Delay, FxBlock::Texture, FxBlock::Filter};
    proc.setFxOrder(order);
    proc.setFxBypass(FxBlock::Texture, true);
    block();
    CHECK(proc.getPluginState().order == order);
    CHECK(proc.getPluginState().bypass[static_cast<std::size_t>(FxBlock::Texture)]);
    CHECK(proc.meterSnapshot().playedNote[0] == 60);  // a reseed would have cleared the note

    proc.setFxOrder({FxBlock::Filter, FxBlock::Filter, FxBlock::Delay, FxBlock::Space});
    CHECK(proc.getPluginState().order == defaultFxOrder());

    // Control: a new seed does reseed and clears the note.
    auto st = proc.getPluginState();
    st.seed += 1;
    proc.setPluginState(st);
    block();
    CHECK(proc.meterSnapshot().playedNote[0] == 0);
}

TEST_CASE("output sliders write the parameters", "[ui][editview]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    ui::EditView view(proc);
    view.setSize(900 - 16, 560 - 34 - 16);
    auto& fx = view.fxPanel();
    const char* ids[3] = {"dd.output.pan", "dd.output.width", "dd.output.volume"};
    for (int i = 0; i < 3; ++i)
    {
        auto& sl = fx.outputSlider(i);
        const auto* p = proc.parameters().getParameter(ids[i]);
        const double target = sl.proportionOfLengthToValue(0.25);
        sl.setValue(target, juce::sendNotificationSync);
        CHECK(getParam(proc.parameters(), ids[i]) == Catch::Approx(p->convertFrom0to1(p->convertTo0to1(static_cast<float>(target)))).margin(0.01));
        CHECK(sl.getParentComponent()->getHeight() > 10);
    }
    // Every block still fits with the output row at the minimum window size.
    for (auto b : {FxBlock::Filter, FxBlock::Texture, FxBlock::Delay, FxBlock::Space})
    {
        fx.showBlock(b);
        for (int i = 0; i < 3; ++i)
            CHECK(fx.getLocalBounds().contains(fx.outputSlider(i).getParentComponent()->getBounds()));
    }
}
