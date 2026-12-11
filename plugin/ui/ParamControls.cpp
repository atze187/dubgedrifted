#include "plugin/ui/ParamControls.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

void styleCaption(juce::Label& label, const juce::String& text)
{
    label.setText(text.toUpperCase(), juce::dontSendNotification);
    label.setFont(panel::mono(9.0f));
    label.setColour(juce::Label::textColourId, panel::kDim);
    label.setJustificationType(juce::Justification::centredLeft);
    label.setBorderSize(juce::BorderSize<int>(0));
    label.setInterceptsMouseClicks(false, false);
}

ParamSlider::ParamSlider(juce::AudioProcessorValueTreeState& apvts, const juce::String& id,
                         const juce::String& caption)
{
    styleCaption(caption_, caption);
    addAndMakeVisible(caption_);

    slider_.setSliderStyle(juce::Slider::LinearHorizontal);
    slider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 54, 16);
    slider_.setColour(juce::Slider::trackColourId, panel::kAccent);
    slider_.setColour(juce::Slider::backgroundColourId, panel::kEdge);
    slider_.setColour(juce::Slider::thumbColourId, panel::kText);
    if (const auto* p = dynamic_cast<const juce::RangedAudioParameter*>(apvts.getParameter(id)))
    {
        const auto r = p->getNormalisableRange();
        if (r.start < 0.0f && r.end > 0.0f && std::abs(r.start + r.end) < 1.0e-6f)
            slider_.getProperties().set(PanelLook::kBipolar, true);
    }
    addAndMakeVisible(slider_);
    attachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, id, slider_);
}

void ParamSlider::resized()
{
    auto r = getLocalBounds();
    const int capH = std::min(11, r.getHeight() / 2);
    caption_.setBounds(r.removeFromTop(capH));
    slider_.setBounds(r);
}

ParamToggle::ParamToggle(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, const juce::String& text)
    : juce::TextButton(text.toUpperCase())
{
    setClickingTogglesState(true);
    attachment_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, id, *this);
}

ParamCombo::ParamCombo(juce::AudioProcessorValueTreeState& apvts, const juce::String& id)
{
    if (const auto* p = dynamic_cast<const juce::AudioParameterChoice*>(apvts.getParameter(id)))
        addItemList(p->choices, 1);
    setColour(juce::ComboBox::backgroundColourId, panel::kLcd);
    setColour(juce::ComboBox::textColourId, panel::kAmber);
    setColour(juce::ComboBox::outlineColourId, panel::kEdge);
    setColour(juce::ComboBox::arrowColourId, panel::kDim);
    attachment_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apvts, id, *this);
}

void layoutGrid(juce::Rectangle<int> area, const std::vector<juce::Component*>& items, int columns, int rowHeight,
                int gap)
{
    if (columns < 1 || items.empty())
        return;
    const int colW = (area.getWidth() - gap * (columns - 1)) / columns;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const int col = static_cast<int>(i) % columns;
        const int row = static_cast<int>(i) / columns;
        items[i]->setBounds(area.getX() + col * (colW + gap), area.getY() + row * (rowHeight + gap), colW, rowHeight);
    }
}

} // namespace dd::ui
