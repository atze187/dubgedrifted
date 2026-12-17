// MIDI learn for the eight CC slots: processor API (learn, cancel, clear, persistence) and the CC page of
// the modulation panel.
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/CcPanel.h"
#include "plugin/ui/EditView.h"

using namespace dd;

namespace {

struct Fixture
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;

    Fixture()
    {
        proc.setPlayConfigDetails(0, 2, 48000.0, 256);
        proc.prepareToPlay(48000.0, 256);
    }

    void run(int cc = -1)
    {
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        if (cc >= 0)
            midi.addEvent(juce::MidiMessage::controllerEvent(1, cc, 100), 10);
        buf.clear();
        proc.processBlock(buf, midi);
    }

    int stored(int slot) { return proc.getPluginState().ccAssignments[static_cast<std::size_t>(slot)]; }
    int inEngine(int slot) const { return proc.engineForTest().ccAssignment(slot); }

    void learn(int slot, int cc)
    {
        proc.requestLearn(slot);
        run(cc);
        run();
    }
};

// A user click on a button (Button::triggerClick is asynchronous).
void click(juce::Button& b)
{
    REQUIRE(b.isEnabled());
    REQUIRE(b.onClick != nullptr);
    b.onClick();
}

void reload(DubgedriftedProcessor& from, DubgedriftedProcessor& to)
{
    juce::MemoryBlock blob;
    from.getStateInformation(blob);
    to.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
}

} // namespace

TEST_CASE("a learn is reported as running until a cc arrives", "[cclearn]")
{
    Fixture f;
    CHECK(f.proc.learningSlot() == -1);
    f.proc.requestLearn(2);
    CHECK(f.proc.learningSlot() == 2); // before the audio thread has seen it
    f.run();
    CHECK(f.proc.learningSlot() == 2);
    f.run(1); // the mod wheel is not learnable
    CHECK(f.proc.learningSlot() == 2);
    f.run(74);
    CHECK(f.proc.learningSlot() == -1);
    CHECK(f.stored(2) == 74);
}

TEST_CASE("a learn for another slot replaces the running one", "[cclearn]")
{
    Fixture f;
    f.proc.requestLearn(2);
    f.run();
    f.proc.requestLearn(5);
    CHECK(f.proc.learningSlot() == 5);
    f.run();
    f.run(74);
    CHECK(f.stored(2) == 0);
    CHECK(f.stored(5) == 74);
}

TEST_CASE("cancelling a running learn leaves the next cc unassigned", "[cclearn]")
{
    Fixture f;
    f.proc.requestLearn(3);
    f.run();
    REQUIRE(f.proc.engineForTest().isCcLearning(3));
    f.proc.cancelLearn();
    CHECK(f.proc.learningSlot() == -1);
    f.run(74);
    CHECK_FALSE(f.proc.engineForTest().isCcLearning(3));
    CHECK(f.stored(3) == 0);
    CHECK(f.inEngine(3) == 0);
}

TEST_CASE("cancelling before the audio thread saw the request", "[cclearn]")
{
    Fixture f;
    f.proc.requestLearn(3);
    f.proc.cancelLearn();
    f.run(74);
    CHECK(f.stored(3) == 0);
}

TEST_CASE("prepareToPlay ends a running learn", "[cclearn]")
{
    Fixture f;
    f.proc.requestLearn(3);
    f.run();
    f.proc.prepareToPlay(48000.0, 256);
    CHECK(f.proc.learningSlot() == -1);
}

TEST_CASE("clearing a slot frees it in the state and in the engine", "[cclearn]")
{
    Fixture f;
    f.learn(1, 74);
    f.learn(4, 21);
    REQUIRE(f.inEngine(1) == 74);
    f.proc.clearCcAssignment(1);
    CHECK(f.stored(1) == 0);
    CHECK(f.stored(4) == 21);
    f.run();
    CHECK(f.inEngine(1) == 0);
    CHECK(f.inEngine(4) == 21);
}

TEST_CASE("clearing right after a learn, before the next block, frees the engine slot", "[cclearn]")
{
    Fixture f;
    f.proc.requestLearn(1);
    f.run(74); // learned in this block; no further block before the clear
    REQUIRE(f.stored(1) == 74);
    f.proc.clearCcAssignment(1);
    f.run();
    CHECK(f.stored(1) == 0);
    CHECK(f.inEngine(1) == 0);
}

TEST_CASE("clearing the slot that is learning cancels the learn", "[cclearn]")
{
    Fixture f;
    f.learn(1, 21);
    f.proc.requestLearn(1);
    f.run();
    f.proc.clearCcAssignment(1);
    CHECK(f.proc.learningSlot() == -1);
    f.run(74);
    CHECK(f.stored(1) == 0);
    CHECK(f.inEngine(1) == 0);
}

TEST_CASE("clearing another slot keeps the learn running", "[cclearn]")
{
    Fixture f;
    f.learn(1, 21);
    f.proc.requestLearn(2);
    f.run();
    f.proc.clearCcAssignment(1);
    CHECK(f.proc.learningSlot() == 2);
    f.run();
    f.run(74);
    CHECK(f.stored(2) == 74);
}

TEST_CASE("clearing an invalid slot does nothing", "[cclearn]")
{
    Fixture f;
    f.learn(0, 74);
    f.proc.clearCcAssignment(-1);
    f.proc.clearCcAssignment(8);
    CHECK(f.stored(0) == 74);
}

TEST_CASE("a learned assignment survives state save and load", "[cclearn]")
{
    Fixture f;
    f.learn(6, 74);
    Fixture g;
    reload(f.proc, g.proc);
    CHECK(g.stored(6) == 74);
    g.run();
    CHECK(g.inEngine(6) == 74);
}

TEST_CASE("a cleared assignment stays cleared through state save and load", "[cclearn]")
{
    Fixture f;
    f.learn(6, 74);
    f.learn(7, 21);
    f.proc.clearCcAssignment(6);
    Fixture g;
    g.learn(6, 99); // must be replaced by the loaded state
    reload(f.proc, g.proc);
    CHECK(g.stored(6) == 0);
    CHECK(g.stored(7) == 21);
    g.run();
    CHECK(g.inEngine(6) == 0);
    CHECK(g.inEngine(7) == 21);
}

TEST_CASE("loading a host state cancels a learn", "[cclearn]")
{
    Fixture f;
    DubgedriftedProcessor other;
    f.proc.requestLearn(3);
    reload(other, f.proc);
    CHECK(f.proc.learningSlot() == -1);
    f.run();
    f.run(74);
    CHECK(f.stored(3) == 0);
}

TEST_CASE("loading a preset cancels a learn", "[cclearn]")
{
    Fixture f;
    const auto preset = f.proc.captureCurrent("Plain");
    f.proc.requestLearn(3);
    f.proc.loadPreset(preset, "Test");
    CHECK(f.proc.learningSlot() == -1);
    for (int i = 0; i < 40; ++i) // through fade out and fade in
        f.run();
    f.run(74);
    CHECK(f.stored(3) == 0);
}

TEST_CASE("cc page shows the assignment of every slot", "[cclearn][ui]")
{
    Fixture f;
    ui::CcPanel panel(f.proc);
    for (int s = 0; s < 8; ++s)
    {
        CHECK(panel.readoutText(s) == "---");
        CHECK(panel.learnButton(s).getButtonText() == "LEARN");
        CHECK_FALSE(panel.clearButton(s).isEnabled());
    }
    f.learn(2, 74);
    panel.refresh();
    CHECK(panel.readoutText(2) == "MIDI 74");
    CHECK(panel.clearButton(2).isEnabled());
    CHECK(panel.readoutText(3) == "---");
}

TEST_CASE("cc page starts and cancels a learn", "[cclearn][ui]")
{
    Fixture f;
    ui::CcPanel panel(f.proc);
    click(panel.learnButton(4));
    CHECK(f.proc.learningSlot() == 4);
    CHECK(panel.learnButton(4).getButtonText() == "CANCEL");
    CHECK(panel.readoutText(4) == "WAITING");
    click(panel.learnButton(4));
    CHECK(f.proc.learningSlot() == -1);
    CHECK(panel.learnButton(4).getButtonText() == "LEARN");
    CHECK(panel.readoutText(4) == "---");

    click(panel.learnButton(4));
    click(panel.learnButton(6)); // moves the learn to another slot
    CHECK(f.proc.learningSlot() == 6);
    CHECK(panel.learnButton(4).getButtonText() == "LEARN");
    f.run();
    f.run(21);
    panel.refresh();
    CHECK(panel.learnButton(6).getButtonText() == "LEARN");
    CHECK(panel.readoutText(6) == "MIDI 21");
}

TEST_CASE("cc page clears an assignment", "[cclearn][ui]")
{
    Fixture f;
    f.learn(0, 74);
    ui::CcPanel panel(f.proc);
    click(panel.clearButton(0));
    CHECK(f.stored(0) == 0);
    CHECK(panel.readoutText(0) == "---");
    CHECK_FALSE(panel.clearButton(0).isEnabled());
}

TEST_CASE("the edit view has a cc tab that follows the processor", "[cclearn][ui]")
{
    Fixture f;
    ui::EditView view(f.proc);
    view.setSize(1184, 710);
    auto& mod = view.modPanel();
    CHECK_FALSE(mod.ccPanel().isVisible());
    mod.setTab(ui::ModPanel::Tab::Cc);
    CHECK(mod.ccPanel().isVisible());
    f.learn(5, 74);
    view.tick();
    CHECK(mod.ccPanel().readoutText(5) == "MIDI 74");
    mod.setTab(ui::ModPanel::Tab::Env);
    CHECK_FALSE(mod.ccPanel().isVisible());
}

TEST_CASE("closing the editor cancels a running learn", "[cclearn][ui]")
{
    Fixture f;
    {
        ui::EditView view(f.proc);
        click(view.modPanel().ccPanel().learnButton(1));
        REQUIRE(f.proc.learningSlot() == 1);
    }
    CHECK(f.proc.learningSlot() == -1);
    f.run();
    f.run(74);
    CHECK(f.stored(1) == 0);
}

TEST_CASE("cc page controls fit at the minimum panel height", "[cclearn][ui]")
{
    Fixture f;
    ui::EditView view(f.proc);
    for (const auto size : {juce::Point<int>(884, 510), juce::Point<int>(1184, 710)})
    {
        view.setSize(size.x, size.y);
        auto& mod = view.modPanel();
        mod.setTab(ui::ModPanel::Tab::Cc);
        auto& panel = mod.ccPanel();
        CHECK(mod.getLocalBounds().contains(panel.getBounds()));
        juce::RectangleList<int> used;
        for (int s = 0; s < 8; ++s)
            for (auto* b : {&panel.learnButton(s), &panel.clearButton(s)})
            {
                INFO("slot " << s << " " << b->getButtonText());
                CHECK(b->getWidth() >= 40);
                CHECK(b->getHeight() >= 16);
                CHECK(panel.getLocalBounds().contains(b->getBounds()));
                CHECK_FALSE(used.intersectsRectangle(b->getBounds()));
                used.add(b->getBounds());
            }
    }
}
