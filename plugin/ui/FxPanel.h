#pragma once
#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/fx/FxChain.h"
#include "plugin/ui/ParamControls.h"

namespace dd::ui {

// The controls of one effect block at a time (Filter, Texture, Delay, or Space with the reverb and the
// shimmer side by side). Shows a hint when no block is selected. All controls are bound to parameters.
class FxPanel final : public juce::Component
{
public:
    explicit FxPanel(juce::AudioProcessorValueTreeState& apvts);

    void showBlock(std::optional<FxBlock> block);
    std::optional<FxBlock> shownBlock() const { return shown_; }
    // Output stage sliders (always shown): 0 pan, 1 width, 2 volume.
    juce::Slider& outputSlider(int i) { return output_[static_cast<std::size_t>(std::clamp(i, 0, 2))]->slider(); }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct Group
    {
        juce::Label title;
        std::vector<std::unique_ptr<juce::Component>> controls;
    };

    void addSlider(Group& g, const juce::String& id, const juce::String& caption);
    void addToggle(Group& g, const juce::String& id, const juce::String& text);
    void addCombo(Group& g, const juce::String& id);
    void build();
    void layoutGroup(Group& g, juce::Rectangle<int> area);

    juce::AudioProcessorValueTreeState& apvts_;
    std::optional<FxBlock> shown_;
    juce::Label hint_;
    // Filter, Texture, Delay, Reverb, Shimmer
    std::array<Group, 5> groups_;
    juce::Label outputTitle_;
    std::array<std::unique_ptr<ParamSlider>, 3> output_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxPanel)
};

} // namespace dd::ui
