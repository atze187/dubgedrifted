#include "plugin/ui/FxPanel.h"
#include "plugin/ui/FxList.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
constexpr int kRowH = 30;
constexpr int kTitleH = 16;
constexpr int kOutRowH = 26;
// Groups shown per block: indices into groups_.
std::vector<int> groupsOf(FxBlock b)
{
    switch (b)
    {
        case FxBlock::Filter: return {0};
        case FxBlock::Texture: return {1};
        case FxBlock::Delay: return {2};
        case FxBlock::Space: return {3, 4};
    }
    return {};
}
} // namespace

FxPanel::FxPanel(juce::AudioProcessorValueTreeState& apvts) : apvts_(apvts)
{
    styleCaption(hint_, "Select an effect in the list");
    hint_.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(hint_);
    build();
    showBlock(std::nullopt);
}

void FxPanel::addSlider(Group& g, const juce::String& id, const juce::String& caption)
{
    g.controls.push_back(std::make_unique<ParamSlider>(apvts_, "dd." + id, caption));
    addChildComponent(*g.controls.back());
}

void FxPanel::addToggle(Group& g, const juce::String& id, const juce::String& text)
{
    g.controls.push_back(std::make_unique<ParamToggle>(apvts_, "dd." + id, text));
    addChildComponent(*g.controls.back());
}

void FxPanel::addCombo(Group& g, const juce::String& id)
{
    g.controls.push_back(std::make_unique<ParamCombo>(apvts_, "dd." + id));
    addChildComponent(*g.controls.back());
}

void FxPanel::build()
{
    const char* titles[5] = {"FILTER", "TEXTURE", "DELAY", "REVERB", "SHIMMER"};
    for (std::size_t i = 0; i < groups_.size(); ++i)
    {
        styleCaption(groups_[i].title, titles[i]);
        groups_[i].title.setFont(panel::mono(10.0f, true));
        groups_[i].title.setColour(juce::Label::textColourId, panel::kText);
        addChildComponent(groups_[i].title);
    }
    styleCaption(outputTitle_, "OUTPUT");
    outputTitle_.setFont(panel::mono(10.0f, true));
    outputTitle_.setColour(juce::Label::textColourId, panel::kText);
    addAndMakeVisible(outputTitle_);
    const char* outIds[3] = {"dd.output.pan", "dd.output.width", "dd.output.volume"};
    const char* outCaptions[3] = {"Pan", "Width", "Volume"};
    for (std::size_t i = 0; i < 3; ++i)
    {
        output_[i] = std::make_unique<ParamSlider>(apvts_, outIds[i], outCaptions[i]);
        addAndMakeVisible(*output_[i]);
    }

    auto& f = groups_[0];
    addSlider(f, "filter.type", "Type"); // a 0..1 morph, not a choice: a combo would have no items
    addSlider(f, "filter.cutoff", "Cutoff");
    addSlider(f, "filter.resonance", "Resonance");
    addSlider(f, "filter.drive", "Drive");
    addSlider(f, "filter.mix", "Mix");

    auto& t = groups_[1];
    addSlider(t, "texture.saturation", "Saturation");
    addSlider(t, "texture.resonatorFreq", "Resonator Freq");
    addSlider(t, "texture.resonatorFeedback", "Resonator Fb");
    addSlider(t, "texture.bitDepth", "Bit Depth");
    addSlider(t, "texture.crushRate", "Crush Rate");
    addSlider(t, "texture.crushMix", "Crush Mix");
    addSlider(t, "texture.mix", "Mix");

    auto& d = groups_[2];
    addToggle(d, "delay.sync", "Sync");
    addCombo(d, "delay.division");
    addSlider(d, "delay.time", "Time");
    addSlider(d, "delay.feedback", "Feedback");
    addSlider(d, "delay.tone", "Tone");
    addSlider(d, "delay.wow", "Wow");
    addSlider(d, "delay.mix", "Mix");

    auto& r = groups_[3];
    addSlider(r, "reverb.size", "Size");
    addSlider(r, "reverb.decay", "Decay");
    addSlider(r, "reverb.damping", "Damping");
    addSlider(r, "reverb.mix", "Mix");
    addToggle(r, "reverb.freeze", "Freeze");

    auto& s = groups_[4];
    addSlider(s, "shimmer.amount", "Amount");
    addSlider(s, "shimmer.mix", "Mix");
    addSlider(s, "shimmer.feedback", "Feedback");
    addSlider(s, "shimmer.pitch", "Pitch");
    addSlider(s, "shimmer.diffusion", "Diffusion");
    addSlider(s, "shimmer.tone", "Tone");
}

void FxPanel::showBlock(std::optional<FxBlock> block)
{
    shown_ = block;
    for (auto& g : groups_)
    {
        g.title.setVisible(false);
        for (auto& c : g.controls)
            c->setVisible(false);
    }
    hint_.setVisible(!block.has_value());
    if (block)
        for (int gi : groupsOf(*block))
        {
            auto& g = groups_[static_cast<std::size_t>(gi)];
            g.title.setVisible(true);
            for (auto& c : g.controls)
                c->setVisible(true);
        }
    resized();
    repaint();
}

void FxPanel::paint(juce::Graphics& g)
{
    g.setColour(panel::kStrip);
    g.fillRect(getLocalBounds());
    g.setColour(panel::kEdge);
    g.drawRect(getLocalBounds(), 1);
}

void FxPanel::layoutGroup(Group& g, juce::Rectangle<int> area)
{
    g.title.setBounds(area.removeFromTop(kTitleH));
    std::vector<juce::Component*> items;
    for (auto& c : g.controls)
        items.push_back(c.get());
    layoutGrid(area, items, 1, kRowH, 4);
}

void FxPanel::resized()
{
    auto area = getLocalBounds().reduced(8);
    auto out = area.removeFromBottom(kTitleH + 3 * (kOutRowH + 4));
    outputTitle_.setBounds(out.removeFromTop(kTitleH));
    layoutGrid(out, {output_[0].get(), output_[1].get(), output_[2].get()}, 1, kOutRowH, 4);
    area.removeFromBottom(6);
    hint_.setBounds(area);
    if (!shown_)
        return;
    const auto gs = groupsOf(*shown_);
    const int colW = (area.getWidth() - 12 * (static_cast<int>(gs.size()) - 1)) / static_cast<int>(gs.size());
    for (int gi : gs)
    {
        layoutGroup(groups_[static_cast<std::size_t>(gi)], area.removeFromLeft(colW));
        area.removeFromLeft(12);
    }
}

} // namespace dd::ui
