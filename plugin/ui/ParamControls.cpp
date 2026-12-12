#include "plugin/ui/ParamControls.h"
#include <algorithm>
#include <array>
#include <cmath>
#include "plugin/TargetParams.h"
#include "plugin/ui/PanelLook.h"
#include "plugin/ui/ParamText.h"
#include "plugin/ui/SourceScope.h"
#include "plugin/UiTrace.h"
#include <typeinfo>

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

namespace {

// DD_TRACE_UI=1: logs the slider's drag start/end and the mouse events that reach it or its children.
struct SliderTrace final : juce::MouseListener, juce::Slider::Listener
{
    SliderTrace(juce::Slider& s, juce::String id) : slider(s), id_(std::move(id))
    {
        slider.addMouseListener(this, true);
        slider.addListener(this);
    }
    ~SliderTrace() override
    {
        slider.removeMouseListener(this);
        slider.removeListener(this);
    }
    void note(const char* what, const juce::MouseEvent& e) const
    {
        trace::log(juce::String("slider ") + what + " " + id_ + " on " + typeid(*e.eventComponent).name()
                   + " pos=" + e.getPosition().toString() + " buttonDown(slider)="
                   + (slider.isMouseButtonDown() ? "1" : "0") + " buttonDown(source)="
                   + (e.source.isDragging() ? "1" : "0"));
    }
    void mouseDown(const juce::MouseEvent& e) override { note("mouseDown", e); }
    void mouseUp(const juce::MouseEvent& e) override { note("mouseUp", e); }
    void sliderValueChanged(juce::Slider*) override {}
    void sliderDragStarted(juce::Slider*) override { trace::log("slider dragStarted " + id_); }
    void sliderDragEnded(juce::Slider*) override { trace::log("slider dragEnded " + id_); }

    juce::Slider& slider;
    juce::String id_;
};

} // namespace

ParamSlider::ParamSlider(juce::AudioProcessorValueTreeState& apvts, const juce::String& id,
                         const juce::String& caption)
{
    styleCaption(caption_, caption);
    addAndMakeVisible(caption_);

    slider_.setSliderStyle(juce::Slider::LinearHorizontal);
    slider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, kTextBoxW, kTextBoxH);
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
    id_ = id;
    if (const auto* p = dynamic_cast<const juce::RangedAudioParameter*>(apvts.getParameter(id)))
    {
        // units and decimals per kind of parameter; the text box parses what it prints
        const auto text = sliderTextFor(displayKindFor(id, p->getLabel()), p->getLabel(), p->getNormalisableRange().interval);
        slider_.textFromValueFunction = text.toText;
        slider_.valueFromTextFunction = [this, fromText = text.fromText](const juce::String& s) {
            const auto v = fromText(s);
            return v.has_value() ? *v : slider_.getValue();
        };
        slider_.updateText();
        name_ = p->getName(64);
    }
    target_ = paramIdTarget(id);
    if (name_.isEmpty())
        name_ = caption;
    // the attachment listens to the slider; onValueChange is free for the tooltip text
    slider_.onValueChange = [this] { updateTooltip(); };
    updateTooltip();
    if (trace::enabled())
        trace_ = std::make_shared<SliderTrace>(slider_, id);
}

void ParamSlider::updateTooltip()
{
    const auto tip = name_ + ": " + slider_.getTextFromValue(slider_.getValue());
    if (tip == getTooltip())
        return;
    setTooltip(tip);
    slider_.setTooltip(tip);
    // the value box got a snapshot of the tooltip when it was made; a Label cannot compute it
    for (auto* child : slider_.getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child))
            box->setTooltip(tip);
}

void forEachParamSlider(juce::Component& root, const std::function<void(ParamSlider&)>& fn)
{
    for (auto* child : root.getChildren())
    {
        if (auto* ps = dynamic_cast<ParamSlider*>(child))
            fn(*ps);
        else
            forEachParamSlider(*child, fn);
    }
}

void feedModulationStripes(juce::Component& root, const PluginState& s, const Engine::Meter& meter)
{
    std::array<bool, static_cast<std::size_t>(Target::Count)> routed{};
    for (std::size_t i = 0; i < s.slots.size(); ++i)
        if (isLiveSlot(s, i))
            routed[static_cast<std::size_t>(s.slots[i].target)] = true;
    forEachParamSlider(root, [&](ParamSlider& ps) {
        if (const auto t = ps.modTarget())
            ps.setModulation(routed[static_cast<std::size_t>(*t)], meter.targetMod[static_cast<std::size_t>(*t)]);
    });
}

void ParamSlider::setModulation(bool routed, float modulated)
{
    bool show = false;
    float pos = 0.0f;
    if (target_.has_value() && routed && std::isfinite(modulated))
    {
        const auto base = static_cast<float>(slider_.valueToProportionOfLength(slider_.getValue()));
        pos = std::clamp(static_cast<float>(slider_.valueToProportionOfLength(static_cast<double>(modulated))), 0.0f, 1.0f);
        show = std::abs(pos - base) > 0.004f;
    }
    if (show != stripe_ || (show && pos != stripePos_))
    {
        stripe_ = show;
        stripePos_ = show ? pos : 0.0f;
        repaint();
    }
}

void ParamSlider::clearModulation() { setModulation(false, 0.0f); }

void ParamSlider::paintOverChildren(juce::Graphics& g)
{
    if (!stripe_)
        return;
    // Same bar geometry as PanelLook::drawLinearSlider
    const auto track = slider_.getLookAndFeel().getSliderLayout(slider_).sliderBounds.toFloat()
                           .translated(static_cast<float>(slider_.getX()), static_cast<float>(slider_.getY()));
    constexpr float kBar = 8.0f;
    const float top = track.getY() + (track.getHeight() - kBar) * 0.5f;
    const float base = track.getX() + static_cast<float>(slider_.valueToProportionOfLength(slider_.getValue())) * track.getWidth();
    const float mod = track.getX() + stripePos_ * track.getWidth();
    g.setColour(panel::kText.withAlpha(0.28f));
    g.fillRect(std::min(base, mod), top, std::max(1.0f, std::abs(mod - base)), kBar);
    g.setColour(panel::kText.withAlpha(0.9f));
    g.fillRect(mod - 1.0f, top - 1.0f, 2.0f, kBar + 2.0f);
}

void ParamSlider::resized()
{
    auto r = getLocalBounds();
    const int capH = std::min(kCaptionH, r.getHeight() / 2);
    caption_.setBounds(r.removeFromTop(capH));
    slider_.setBounds(r);
    // the value box takes what the bar can spare (a bar keeps at least ~36 px), up to its full width
    const int boxW = std::clamp(r.getWidth() - 36, kTextBoxMinW, kTextBoxW);
    slider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, boxW, std::min(kTextBoxH, std::max(10, r.getHeight())));
    // thin side border on the value box, also when the slider was made before it had the panel look
    for (auto* child : slider_.getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child))
            box->setBorderSize(juce::BorderSize<int>(0, 2, 0, 2));
    // setTextBoxStyle may have made a new value box
    const auto tip = getTooltip();
    for (auto* child : slider_.getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child))
            box->setTooltip(tip);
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
