// Matrix panel: four named groups of eight slots, the "all" tab, row editing and the state/parameter wiring.
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/MatrixPanel.h"
#include "plugin/ui/SlotRow.h"

using namespace dd;

namespace {

constexpr int kAllTab = ui::MatrixPanel::kAllTab;

void setParam(juce::AudioProcessorValueTreeState& a, const juce::String& id, float plain)
{
    auto* p = a.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(plain));
}

float getParam(juce::AudioProcessorValueTreeState& a, const juce::String& id)
{
    return a.getRawParameterValue(id)->load();
}

// A user click on a toggle button (Button::triggerClick is asynchronous).
void click(juce::Button& b) { b.setToggleState(!b.getToggleState(), juce::sendNotificationSync); }

int sourceId(Source s) { return static_cast<int>(s) + 1; }

// Configures a slot through the row controls like a user would (source, destination, amount).
void configure(ui::MatrixPanel& panel, int slot, Source src, Target dst, float amount)
{
    auto& row = panel.row(slot);
    row.sourceCombo().setSelectedId(sourceId(src), juce::sendNotificationSync);
    row.chooseDestination(dst);
    row.amountSlider().setValue(amount, juce::sendNotificationSync);
}

struct Fixture
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    ui::MatrixPanel panel{proc};
    Fixture() { panel.setSize(900, 260); }

    void run(int blocks)
    {
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        for (int i = 0; i < blocks; ++i)
        {
            buf.clear();
            proc.processBlock(buf, midi);
        }
    }
};

bool sameSlot(const ModSlot& a, const ModSlot& b)
{
    return a.on == b.on && a.source == b.source && a.target == b.target && a.amount == b.amount
        && a.amountMod == b.amountMod && a.bipolarSource == b.bipolarSource;
}

} // namespace

TEST_CASE("tab shows eight rows, all tab shows only used slots", "[ui][matrix]")
{
    Fixture f;
    configure(f.panel, 1, Source::Lfo1, Target::FilterCutoff, 0.5f);
    configure(f.panel, 20, Source::Envelope, Target::OutputVolume, 0.25f);
    configure(f.panel, 9, Source::Drift1, Target::Osc1Pitch, -0.5f);

    for (int g = 0; g < 4; ++g)
    {
        f.panel.setTab(g);
        std::vector<int> expected;
        for (int i = 0; i < 8; ++i)
            expected.push_back(g * 8 + i);
        CHECK(f.panel.visibleSlots() == expected);
        for (int s = 0; s < kNumSlots; ++s)
            CHECK(f.panel.row(s).isVisible() == (s / 8 == g));
    }

    f.panel.setTab(kAllTab);
    CHECK(f.panel.visibleSlots() == std::vector<int>{1, 9, 20});
    for (int s = 0; s < kNumSlots; ++s)
        CHECK(f.panel.row(s).isVisible() == (s == 1 || s == 9 || s == 20));

    // A cleared slot leaves the all tab, a new one joins it in slot order.
    f.panel.row(9).doubleClicked();
    configure(f.panel, 5, Source::Random1, Target::DelayTime, 0.1f);
    CHECK(f.panel.visibleSlots() == std::vector<int>{1, 5, 20});
}

TEST_CASE("double click on a row clears it", "[ui][matrix]")
{
    Fixture f;
    configure(f.panel, 2, Source::Lfo2, Target::ReverbMix, 0.75f); // automatable slot
    configure(f.panel, 12, Source::Lfo3, Target::DelayFeedback, -0.5f);
    f.panel.row(12).amountModCombo().setSelectedId(sourceId(Source::ModWheel), juce::sendNotificationSync);
    click(f.panel.row(12).polarityButton());
    REQUIRE(f.proc.getPluginState().slots[12].bipolarSource);
    REQUIRE(f.proc.getPluginState().slots[12].on);

    f.panel.row(12).doubleClicked();
    f.panel.row(2).doubleClicked();

    const auto s = f.proc.getPluginState();
    CHECK(sameSlot(s.slots[12], ModSlot{}));
    CHECK(sameSlot(s.slots[2], ModSlot{}));
    CHECK(getParam(f.proc.parameters(), slotAmountId(2)) == 0.0f);
    CHECK(f.panel.row(12).amountSlider().getValue() == Catch::Approx(0.0).margin(1.0e-9));
    CHECK(f.panel.row(12).sourceCombo().getSelectedId() == sourceId(Source::None));
    CHECK(f.panel.row(12).amountModCombo().getSelectedId() == sourceId(Source::None));
    CHECK_FALSE(f.panel.row(12).numberButton().getToggleState());
    CHECK_FALSE(f.panel.row(12).polarityButton().getToggleState());
    // other rows stay as they were
    configure(f.panel, 3, Source::Lfo1, Target::FilterMix, 0.3f);
    f.panel.row(4).doubleClicked();
    CHECK(f.proc.getPluginState().slots[3].target == Target::FilterMix);
}

TEST_CASE("group switch disables all eight slots without clearing", "[ui][matrix]")
{
    Fixture f;
    f.proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    f.proc.prepareToPlay(48000.0, 256);
    setParam(f.proc.parameters(), "dd.lfo1.rate", 8.0f);
    configure(f.panel, 0, Source::Lfo1, Target::OutputPan, 1.0f);
    configure(f.panel, 6, Source::Envelope, Target::FilterMix, -0.5f);
    configure(f.panel, 8, Source::Lfo1, Target::OutputWidth, 0.5f); // group B, must stay active
    const auto before = f.proc.getPluginState();

    auto panSpread = [&] {
        float lo = 1.0e9f, hi = -1.0e9f;
        for (int i = 0; i < 60; ++i)
        {
            f.run(1);
            const float v = f.proc.meterSnapshot().targetMod[static_cast<std::size_t>(Target::OutputPan)];
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        return hi - lo;
    };
    auto widthSpread = [&] {
        float lo = 1.0e9f, hi = -1.0e9f;
        for (int i = 0; i < 60; ++i)
        {
            f.run(1);
            const float v = f.proc.meterSnapshot().targetMod[static_cast<std::size_t>(Target::OutputWidth)];
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        return hi - lo;
    };

    CHECK(panSpread() > 0.5f);

    click(f.panel.groupSwitch(0)); // off
    f.run(2);                              // the new state reaches the engine
    CHECK_FALSE(f.proc.getPluginState().groupOn[0]);
    CHECK(f.proc.audioStateForTest().groupOn[0] == false);
    CHECK(panSpread() < 1.0e-4f);   // engine-visible: the slots of group A no longer modulate
    CHECK(widthSpread() > 0.1f);    // group B is untouched
    for (int s = 0; s < 8; ++s)     // nothing cleared
        CHECK(sameSlot(f.proc.getPluginState().slots[static_cast<std::size_t>(s)], before.slots[static_cast<std::size_t>(s)]));
    CHECK(f.panel.row(0).value().on);
    CHECK(f.panel.row(0).value().source == Source::Lfo1);
    CHECK(getParam(f.proc.parameters(), slotAmountId(0)) == Catch::Approx(1.0f));

    click(f.panel.groupSwitch(0)); // on again
    f.run(2);
    CHECK(f.proc.getPluginState().groupOn[0]);
    CHECK(panSpread() > 0.5f);
    for (int s = 0; s < 8; ++s)
        CHECK(sameSlot(f.proc.getPluginState().slots[static_cast<std::size_t>(s)], before.slots[static_cast<std::size_t>(s)]));
}

TEST_CASE("tab badge shows number of used slots", "[ui][matrix]")
{
    Fixture f;
    for (int t = 0; t < 5; ++t)
        CHECK(f.panel.tabBadge(t) == 0);

    configure(f.panel, 0, Source::Lfo1, Target::FilterCutoff, 0.1f);
    configure(f.panel, 7, Source::Lfo2, Target::FilterMix, 0.1f);
    configure(f.panel, 8, Source::Lfo3, Target::DelayTime, 0.1f);
    CHECK(f.panel.tabBadge(0) == 2);
    CHECK(f.panel.tabBadge(1) == 1);
    CHECK(f.panel.tabBadge(2) == 0);
    CHECK(f.panel.tabBadge(kAllTab) == 3);

    // Half-configured slots do not count; a switched-off (but configured) one does.
    f.panel.row(16).sourceCombo().setSelectedId(sourceId(Source::Lfo1), juce::sendNotificationSync);
    CHECK(f.panel.tabBadge(2) == 0);
    click(f.panel.row(0).numberButton());
    CHECK_FALSE(f.proc.getPluginState().slots[0].on);
    CHECK(f.panel.tabBadge(0) == 2);

    f.panel.row(7).doubleClicked();
    CHECK(f.panel.tabBadge(0) == 1);
    CHECK(f.panel.tabBadge(kAllTab) == 2);

    // State loaded from outside shows up after a refresh.
    auto s = f.proc.getPluginState();
    s.slots[31].source = Source::Cc1;
    s.slots[31].target = Target::OutputVolume;
    s.slots[31].on = true;
    f.proc.setPluginState(s);
    f.panel.refresh();
    CHECK(f.panel.tabBadge(3) == 1);
    CHECK(f.panel.tabBadge(kAllTab) == 3);
}

TEST_CASE("rename tab stores the name in the state", "[ui][matrix]")
{
    Fixture f;
    CHECK(f.panel.tabTitle(1) == "B");
    f.panel.beginRename(1);
    REQUIRE(f.panel.renameEditor() != nullptr);
    CHECK(f.panel.renameEditor()->getText() == "B");
    f.panel.renameEditor()->setText("Pads", false);
    f.panel.renameEditor()->onReturnKey();

    CHECK(f.proc.getPluginState().groupNames[1] == "Pads");
    CHECK(f.panel.tabTitle(1) == "Pads");
    CHECK(f.panel.renameEditor() == nullptr);

    // Escape keeps the old name.
    f.panel.beginRename(1);
    f.panel.renameEditor()->setText("Nope", false);
    f.panel.renameEditor()->onEscapeKey();
    CHECK(f.proc.getPluginState().groupNames[1] == "Pads");
    CHECK(f.panel.renameEditor() == nullptr);

    // The name is cleaned like a loaded one (control characters, length).
    f.panel.beginRename(3);
    f.panel.renameEditor()->setText("  " + juce::String(juce::CharPointer_UTF8("Very long group name that does not fit")), false);
    f.panel.renameEditor()->onReturnKey();
    CHECK(f.proc.getPluginState().groupNames[3].length() <= kMaxGroupNameLength);
    CHECK(f.proc.getPluginState().groupNames[3].startsWith("Very long"));

    // The all tab cannot be renamed.
    f.panel.beginRename(kAllTab);
    CHECK(f.panel.renameEditor() == nullptr);
}

TEST_CASE("slot amounts 1 to 8 follow automation", "[ui][matrix]")
{
    Fixture f;
    auto& apvts = f.proc.parameters();

    // parameter -> row, for all eight automatable slots
    for (int s = 0; s < 8; ++s)
    {
        const float v = -0.8f + 0.2f * static_cast<float>(s);
        setParam(apvts, slotAmountId(s), v);
        CHECK(f.panel.row(s).amountSlider().getValue() == Catch::Approx(v).margin(1.0e-6));
        CHECK(f.panel.row(s).value().amount == Catch::Approx(v).margin(1.0e-6));
    }

    // row -> parameter (not into the state, which the engine ignores for these slots)
    f.panel.row(3).amountSlider().setValue(0.4, juce::sendNotificationSync);
    CHECK(getParam(apvts, slotAmountId(3)) == Catch::Approx(0.4f));

    // percent display
    CHECK(f.panel.row(3).amountSlider().getTextFromValue(0.4) == "+40%");
    CHECK(f.panel.row(3).amountSlider().getTextFromValue(-1.0) == "-100%");

    // slots 9..32 live in the plugin state only
    f.panel.row(8).amountSlider().setValue(-0.35, juce::sendNotificationSync);
    f.panel.row(31).amountSlider().setValue(0.9, juce::sendNotificationSync);
    CHECK(f.proc.getPluginState().slots[8].amount == Catch::Approx(-0.35f));
    CHECK(f.proc.getPluginState().slots[31].amount == Catch::Approx(0.9f));
    CHECK(apvts.getParameter("dd.mod.slot9.amount") == nullptr);

    // a state loaded from outside shows in the rows after a refresh
    auto s = f.proc.getPluginState();
    s.slots[20].amount = 0.6f;
    f.proc.setPluginState(s);
    f.panel.refresh();
    CHECK(f.panel.row(20).amountSlider().getValue() == Catch::Approx(0.6));
}

TEST_CASE("destination menu lists every target exactly once", "[ui][matrix]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto menu = ui::SlotRow::buildDestinationMenu(Target::Count);

    std::map<int, int> seen;        // target index -> times listed
    std::map<int, juce::String> group; // target index -> submenu title
    int noneItems = 0;
    std::vector<juce::String> groupTitles;

    juce::PopupMenu::MenuItemIterator top(menu, false);
    while (top.next())
    {
        const auto& item = top.getItem();
        if (item.subMenu != nullptr)
        {
            groupTitles.push_back(item.text);
            juce::PopupMenu::MenuItemIterator sub(*item.subMenu, false);
            while (sub.next())
            {
                const auto& si = sub.getItem();
                REQUIRE(si.subMenu == nullptr);
                const int t = si.itemID - ui::SlotRow::kFirstTargetId;
                REQUIRE(t >= 0);
                REQUIRE(t < static_cast<int>(Target::Count));
                ++seen[t];
                group[t] = item.text;
                CHECK(si.text == targetName(static_cast<Target>(t)));
            }
        }
        else if (item.itemID == ui::SlotRow::kNoneId)
            ++noneItems;
        else if (!item.isSeparator)
            FAIL("unexpected top level item " << item.text);
    }
    CHECK(noneItems == 1);
    REQUIRE(static_cast<int>(groupTitles.size()) == kNumTargetGroups);
    for (int g = 0; g < kNumTargetGroups; ++g)
        CHECK(groupTitles[static_cast<std::size_t>(g)] == targetGroupName(g));
    REQUIRE(static_cast<int>(seen.size()) == static_cast<int>(Target::Count));
    for (int t = 0; t < static_cast<int>(Target::Count); ++t)
    {
        CHECK(seen[t] == 1);
        CHECK(group[t] == targetGroupName(targetGroup(static_cast<Target>(t))));
    }
    // modulator targets sit under "Modulators"
    CHECK(group[static_cast<int>(Target::Lfo1Rate)] == "Modulators");
    CHECK(group[static_cast<int>(Target::Drift4Range)] == "Modulators");
}

TEST_CASE("empty name for a tab falls back to A to D", "[ui][matrix]")
{
    Fixture f;
    for (int g = 0; g < 4; ++g)
    {
        f.panel.beginRename(g);
        f.panel.renameEditor()->setText("Custom", false);
        f.panel.renameEditor()->onReturnKey();
        REQUIRE(f.panel.tabTitle(g) == "Custom");

        f.panel.beginRename(g);
        f.panel.renameEditor()->setText(g % 2 == 0 ? "" : "   ", false);
        f.panel.renameEditor()->onReturnKey();
        CHECK(f.panel.tabTitle(g) == juce::String::charToString(static_cast<juce::juce_wchar>('A' + g)));
        CHECK(f.proc.getPluginState().groupNames[static_cast<std::size_t>(g)]
              == juce::String::charToString(static_cast<juce::juce_wchar>('A' + g)));
    }
    CHECK(f.panel.tabTitle(kAllTab).equalsIgnoreCase("alle"));
}

TEST_CASE("number button toggles a slot without clearing it", "[ui][matrix]")
{
    Fixture f;
    configure(f.panel, 10, Source::Lfo4, Target::ShimmerMix, 0.8f);
    CHECK(f.proc.getPluginState().slots[10].on); // a slot that becomes complete switches on
    click(f.panel.row(10).numberButton());
    auto s = f.proc.getPluginState().slots[10];
    CHECK_FALSE(s.on);
    CHECK(s.source == Source::Lfo4);
    CHECK(s.target == Target::ShimmerMix);
    CHECK(s.amount == Catch::Approx(0.8f));
    click(f.panel.row(10).numberButton());
    CHECK(f.proc.getPluginState().slots[10].on);

    // changing the source of a switched-off, used slot keeps it off
    click(f.panel.row(10).numberButton());
    f.panel.row(10).sourceCombo().setSelectedId(sourceId(Source::Lfo1), juce::sendNotificationSync);
    CHECK_FALSE(f.proc.getPluginState().slots[10].on);
}

TEST_CASE("slot edits fire the callback and do not reseed", "[ui][matrix]")
{
    Fixture f;
    f.proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    f.proc.prepareToPlay(48000.0, 256);
    setParam(f.proc.parameters(), "dd.osc1.mode", 1.0f);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
    for (int i = 0; i < 2; ++i)
    {
        buf.clear();
        f.proc.processBlock(buf, midi);
        midi.clear();
    }
    REQUIRE(f.proc.meterSnapshot().playedNote[0] == 60);

    int calls = 0;
    int lastSlot = -1;
    ModSlot last;
    f.panel.onSlotChanged = [&](int slot, const ModSlot& m) { ++calls; lastSlot = slot; last = m; };
    configure(f.panel, 9, Source::Lfo1, Target::FilterCutoff, 0.5f);
    click(f.panel.groupSwitch(2));
    f.panel.beginRename(0);
    f.panel.renameEditor()->setText("Lead", false);
    f.panel.renameEditor()->onReturnKey();
    buf.clear();
    f.proc.processBlock(buf, midi);

    CHECK(calls >= 3);
    CHECK(lastSlot == 9);
    CHECK(last.target == Target::FilterCutoff);
    CHECK(f.proc.meterSnapshot().playedNote[0] == 60); // a reseed would have cleared the note
    CHECK(f.proc.getPluginState().groupNames[0] == "Lead");
}
