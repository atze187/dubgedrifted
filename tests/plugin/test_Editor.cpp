// Editor: lässt sich zum Prozessor erzeugen und wieder abbauen.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/Editor.h"

using namespace dd;

TEST_CASE("editor can be created for the processor", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    REQUIRE(proc.hasEditor());
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    REQUIRE(ed != nullptr);
    CHECK(dynamic_cast<ui::Editor*>(ed.get()) != nullptr);
    CHECK(ed->getWidth() == ui::kEditorWidth);
    CHECK(ed->getHeight() == ui::kEditorHeight);
    ed.reset();
}
