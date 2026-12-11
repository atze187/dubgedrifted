#pragma once
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace dd::ui {

// A captioned LED-segment slider bound to one parameter (SliderAttachment). A parameter whose range
// is symmetric around zero (shape, pan, ...) is drawn bipolar. The value text comes from the parameter.
class ParamSlider final : public juce::Component
{
public:
    ParamSlider(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& caption);

    juce::Slider& slider() { return slider_; }
    void resized() override;

private:
    juce::Label caption_;
    juce::Slider slider_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment_;
};

// A toggle button bound to a bool parameter (ButtonAttachment).
class ParamToggle final : public juce::TextButton
{
public:
    ParamToggle(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& text);

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment_;
};

// A combo box bound to a choice parameter (ComboBoxAttachment).
class ParamCombo final : public juce::ComboBox
{
public:
    ParamCombo(juce::AudioProcessorValueTreeState& apvts, const juce::String& id);

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment_;
};

// A small dim caption in the panel's monospace font.
void styleCaption(juce::Label& label, const juce::String& text);

// Places the components row by row in a grid of `columns` columns inside `area`.
void layoutGrid(juce::Rectangle<int> area, const std::vector<juce::Component*>& items, int columns, int rowHeight,
                int gap = 6);

} // namespace dd::ui
