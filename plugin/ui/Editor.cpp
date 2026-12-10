#include "plugin/ui/Editor.h"

namespace dd::ui {

Editor::Editor(DubgedriftedProcessor& processor) : juce::AudioProcessorEditor(processor) {
    setResizable(true, true);
    setResizeLimits(kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
    setSize(kEditorWidth, kEditorHeight);
}

void Editor::paint(juce::Graphics& g) { g.fillAll(juce::Colour(0xff15171a)); }

}  // namespace dd::ui
