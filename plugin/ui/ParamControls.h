#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/Engine.h"
#include "engine/ModIds.h"
#include "plugin/PluginState.h"

namespace dd::ui {

// A captioned LED-segment slider bound to one parameter (SliderAttachment). A parameter whose range
// is symmetric around zero (shape, pan, ...) is drawn bipolar. The value text (units, decimals) comes from the parameter's display kind (ParamText.h) and is parsed back
// when typed.
//
// A parameter that a matrix target modulates (dd::paramIdTarget) can show the modulated value as a light
// stripe over the bar, from the set value to the modulated one: the owner feeds it with
// setModulation() from its UI timer. Sliders of parameters that are not matrix targets ignore it.
class ParamSlider final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ParamSlider(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& caption);

    // Smallest height at which caption and slider do not overlap.
    static constexpr int kMinHeight = 24;
    static constexpr int kCaptionH = 10;
    static constexpr int kTextBoxH = 14;
    static constexpr int kTextBoxW = 64;
    static constexpr int kTextBoxMinW = 50;

    juce::Slider& slider() { return slider_; }
    void resized() override;
    // The tooltip (also on the slider and its value box) is "<parameter name>: <value text>", as displayed in the
    // value box, and follows the value.
    void paintOverChildren(juce::Graphics& g) override;

    const juce::String& paramId() const { return id_; }
    // The matrix target of the parameter, if any.
    std::optional<Target> modTarget() const { return target_; }
    // routed: the target has a live matrix slot; modulated: the value the engine applied, in the unit of
    // the parameter (Engine::Meter::targetMod). The stripe shows while routed and the modulated value
    // differs visibly from the set value. No effect on a slider without a target.
    void setModulation(bool routed, float modulated);
    void clearModulation();
    bool stripeVisible() const { return stripe_; }
    // Position of the modulated value along the bar, 0..1 (valid while the stripe is visible).
    float stripeProportion() const { return stripePos_; }

private:
    void updateTooltip();

    juce::String id_;
    juce::String name_;
    std::optional<Target> target_;
    bool stripe_ = false;
    float stripePos_ = 0.0f;

    juce::Label caption_;
    juce::Slider slider_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment_;
    std::shared_ptr<void> trace_; // DD_TRACE_UI only (SliderTrace); after slider_: destroyed first
};

// Calls fn for every ParamSlider below root (any depth, hidden pages included).
void forEachParamSlider(juce::Component& root, const std::function<void(ParamSlider&)>& fn);

// Lights the modulated-value stripe of every ParamSlider below root whose parameter is a target of a live
// matrix slot (switched on, group on, source and destination set); meter.targetMod holds the value. The
// Edit and the Performance view both call this from their timers.
void feedModulationStripes(juce::Component& root, const PluginState& state, const Engine::Meter& meter);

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
