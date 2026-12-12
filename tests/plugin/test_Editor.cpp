// Editor: Rahmen, Ansichtswechsel, Größenänderung, CPU-Anzeige, Aufbau und Abbau.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/Editor.h"
#include "plugin/ui/ParamControls.h"
#include "PluginTestUtil.h"

using namespace dd;

namespace {
ui::Editor& asEditor(const std::unique_ptr<juce::AudioProcessorEditor>& ed)
{
    auto* e = dynamic_cast<ui::Editor*>(ed.get());
    REQUIRE(e != nullptr);
    return *e;
}
} // namespace

TEST_CASE("editor opens at 1200 by 760", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    REQUIRE(proc.hasEditor());
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    REQUIRE(ed != nullptr);
    auto& e = asEditor(ed);
    CHECK(e.getWidth() == 1200);
    CHECK(e.getHeight() == 760);
    CHECK(e.isResizable());
    const auto* c = e.getConstrainer();
    REQUIRE(c != nullptr);
    CHECK(c->getMinimumWidth() == 900);
    CHECK(c->getMinimumHeight() == 560);
    CHECK(c->getMaximumWidth() == 1800);
    CHECK(c->getMaximumHeight() == 1400);
    CHECK(e.view() == ui::Editor::View::Edit);
    ed.reset();
}

TEST_CASE("view toggle switches visible content", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto& e = asEditor(ed);

    CHECK(e.editContent().isVisible());
    CHECK_FALSE(e.performanceContent().isVisible());

    e.setView(ui::Editor::View::Performance);
    CHECK(e.view() == ui::Editor::View::Performance);
    CHECK_FALSE(e.editContent().isVisible());
    CHECK(e.performanceContent().isVisible());
    CHECK(e.performanceContent().getBounds() == e.editContent().getBounds());
    CHECK(e.performanceContent().getHeight() > 0);

    e.setView(ui::Editor::View::Edit);
    CHECK(e.editContent().isVisible());
    CHECK_FALSE(e.performanceContent().isVisible());

    // Der Umschalter im Kopf (onClick; triggerClick wäre asynchron) wirkt wie setView.
    e.viewButton(ui::Editor::View::Performance).onClick();
    CHECK(e.view() == ui::Editor::View::Performance);
    e.viewButton(ui::Editor::View::Edit).onClick();
    CHECK(e.view() == ui::Editor::View::Edit);
}

TEST_CASE("editor survives resize to the limits", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto& e = asEditor(ed);

    const std::pair<int, int> sizes[] = {{900, 560}, {1800, 1400}, {900, 1400}, {1800, 560}, {1200, 760}};
    for (const auto [w, h] : sizes)
    {
        e.setSize(w, h);
        const auto bounds = e.getLocalBounds();
        for (auto view : {ui::Editor::View::Edit, ui::Editor::View::Performance})
        {
            e.setView(view);
            auto& content = view == ui::Editor::View::Edit ? e.editContent() : e.performanceContent();
            CHECK(bounds.contains(content.getBounds()));
            CHECK(content.getWidth() > 0);
            CHECK(content.getHeight() > 0);
            CHECK(bounds.contains(e.presetBarSlot().getBounds()));
            CHECK(e.presetBarSlot().getWidth() > 0);
            CHECK(bounds.contains(e.cpuMeter().getBounds()));
            CHECK(bounds.contains(e.viewButton(ui::Editor::View::Edit).getBounds()));
            CHECK(bounds.contains(e.viewButton(ui::Editor::View::Performance).getBounds()));
            CHECK(content.getY() >= e.cpuMeter().getBottom());
        }
    }
    // Das Begrenzungsobjekt klemmt Größen außerhalb der Grenzen.
    auto* c = e.getConstrainer();
    REQUIRE(c != nullptr);
    juce::Rectangle<int> b(0, 0, 100, 100);
    c->checkBounds(b, juce::Rectangle<int>(0, 0, 1200, 760), juce::Rectangle<int>(0, 0, 4000, 4000), false, false,
                   false, false);
    CHECK(b.getWidth() == 900);
    CHECK(b.getHeight() == 560);
}

TEST_CASE("cpu meter shows a value between 0 and 100", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);

    CHECK(proc.cpuLoadPercent() == 0.0f);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
    for (int i = 0; i < 40; ++i)
    {
        buf.clear();
        proc.processBlock(buf, midi);
        midi.clear();
    }
    const float load = proc.cpuLoadPercent();
    CHECK(load >= 0.0f);
    CHECK(load <= 100.0f);
    CHECK(load > 0.0f);

    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto& e = asEditor(ed);
    e.cpuMeter().setLoadPercent(37.4f);
    CHECK(e.cpuMeter().getText().contains("37"));
    CHECK(e.cpuMeter().percent() == 37.4f);
    e.cpuMeter().setLoadPercent(250.0f);
    CHECK(e.cpuMeter().percent() == 100.0f);
    e.cpuMeter().setLoadPercent(-5.0f);
    CHECK(e.cpuMeter().percent() == 0.0f);
    e.cpuMeter().setLoadPercent(std::nanf(""));
    CHECK(e.cpuMeter().percent() == 0.0f);

    // Die Anzeige holt sich den Wert des Prozessors.
    e.cpuMeter().setLoadPercent(0.0f);
    e.cpuMeter().refresh();
    CHECK(e.cpuMeter().percent() == proc.cpuLoadPercent());
}

TEST_CASE("editor can be created and destroyed 20 times without leaks", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    for (int i = 0; i < 20; ++i)
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        REQUIRE(ed != nullptr);
        if (i % 2 == 1)
            asEditor(ed).setView(ui::Editor::View::Performance);
        ed->setSize(1000 + i * 10, 600 + i * 10);
    }
    // Der JUCE-Leak-Detector meldet nicht freigegebene Objekte beim Beenden der Anwendung; ein Editor,
    // der noch am Prozessor hängt, würde hier bemerkt.
    CHECK(proc.getActiveEditor() == nullptr);
}

TEST_CASE("editor owns a tooltip window so that the tooltips show", "[ui][tooltip]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto& e = asEditor(ed);
    int windows = 0;
    for (auto* child : e.getChildren())
        if (dynamic_cast<juce::TooltipWindow*>(child) != nullptr)
            ++windows;
    CHECK(windows == 1);
    ed.reset(); // Abbau mit TooltipWindow ohne Absturz
}

TEST_CASE("param sliders show name and value as a tooltip", "[ui][tooltip]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    auto& apvts = proc.parameters();
    ui::ParamSlider cutoff(apvts, "dd.filter.cutoff", "Cutoff");
    cutoff.setSize(240, 28);

    const auto tip = cutoff.getTooltip();
    INFO(tip);
    CHECK(tip.containsIgnoreCase("cutoff"));
    CHECK(tip.contains(cutoff.slider().getTextFromValue(cutoff.slider().getValue())));
    // the slider itself and its value box show the same text
    CHECK(cutoff.slider().getTooltip() == tip);
    int boxes = 0;
    for (auto* child : cutoff.slider().getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child))
        {
            CHECK(box->getTooltip() == tip);
            ++boxes;
        }
    CHECK(boxes == 1);

    // follows the value
    cutoff.slider().setValue(500.0, juce::sendNotificationSync);
    const auto moved = cutoff.getTooltip();
    CHECK(moved != tip);
    CHECK(moved.contains(cutoff.slider().getTextFromValue(500.0)));
    CHECK(cutoff.slider().getTooltip() == moved);
}
