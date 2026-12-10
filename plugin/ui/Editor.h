#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/DubgedriftedProcessor.h"

namespace dd::ui {

constexpr int kEditorWidth = 1200;
constexpr int kEditorHeight = 760;
constexpr int kMinWidth = 900;
constexpr int kMinHeight = 560;
constexpr int kMaxWidth = 1800;
constexpr int kMaxHeight = 1400;

// Empty, resizable window for now.
class Editor : public juce::AudioProcessorEditor {
public:
    explicit Editor(DubgedriftedProcessor& processor);
    void paint(juce::Graphics& g) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Editor)
};

}  // namespace dd::ui
