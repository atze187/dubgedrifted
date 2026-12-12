#include "plugin/ui/OscPanel.h"
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
constexpr int kCaptionW = 44;
const char* const kModeNames[3] = {"AUTO", "MIDI", "BOTH"};
const char* const kSliderIds[6] = {"semitones", "cents", "shape", "level", "pan", "width"};
const char* const kSliderCaptions[6] = {"Pitch", "Fine", "Shape", "Level", "Pan", "Phase"};
} // namespace

OscPanel::OscPanel(juce::AudioProcessorValueTreeState& apvts) : apvts_(apvts)
{
    for (int o = 0; o < kNumOsc; ++o)
    {
        auto& s = strips_[idx(o)];
        const juce::String prefix = "dd.osc" + juce::String(o + 1) + ".";

        s.name.setText("OSC " + juce::String(o + 1), juce::dontSendNotification);
        s.name.setFont(panel::mono(11.0f, true));
        s.name.setColour(juce::Label::textColourId, panel::kText);
        addAndMakeVisible(s.name);

        s.wave = std::make_unique<ParamCombo>(apvts, prefix + "wave");
        addAndMakeVisible(*s.wave);

        auto* modeParam = apvts.getParameter(prefix + "mode");
        jassert(modeParam != nullptr);
        s.modeAttachment = std::make_unique<juce::ParameterAttachment>(
            *modeParam, [this, o](float v) {
                const int m = juce::roundToInt(v);
                for (int k = 0; k < 3; ++k)
                    if (auto& b = strips_[idx(o)].mode[idx(k)]; b != nullptr)
                        b->setToggleState(k == m, juce::dontSendNotification);
            });
        for (int m = 0; m < 3; ++m)
        {
            auto b = std::make_unique<juce::TextButton>(kModeNames[m]);
            b->setClickingTogglesState(false);
            b->onClick = [this, o, m] { strips_[idx(o)].modeAttachment->setValueAsCompleteGesture(static_cast<float>(m)); };
            addAndMakeVisible(*b);
            s.mode[idx(m)] = std::move(b);
        }
        s.modeAttachment->sendInitialUpdate();

        s.mute = std::make_unique<ParamToggle>(apvts, prefix + "mute", "Mute");
        addAndMakeVisible(*s.mute);

        panel::styleLcd(s.pitch, panel::kAmber);
        panel::styleLcd(s.note, panel::kAmber);
        panel::styleLcd(s.played, panel::kGreen);
        addAndMakeVisible(s.pitch);
        addAndMakeVisible(s.note);
        addAndMakeVisible(s.played);

        for (std::size_t k = 0; k < 6; ++k)
        {
            s.sliders[k] = std::make_unique<ParamSlider>(apvts, prefix + kSliderIds[k], kSliderCaptions[k]);
            addAndMakeVisible(*s.sliders[k]);
        }
    }
    refresh();
    startTimerHz(30);
}

OscPanel::~OscPanel() { stopTimer(); }

juce::String OscPanel::noteName(int midiNote)
{
    static const char* const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int n = std::clamp(midiNote, 0, 127);
    return juce::String(names[n % 12]) + juce::String(n / 12 - 1);
}

float OscPanel::value(const juce::String& id) const
{
    const auto* v = apvts_.getRawParameterValue(id);
    return v != nullptr ? v->load() : 0.0f;
}

juce::String OscPanel::pitchText(int osc) const
{
    const juce::String p = "dd.osc" + juce::String(static_cast<int>(idx(osc)) + 1) + ".";
    const int st = juce::roundToInt(value(p + "semitones"));
    const int ct = juce::roundToInt(value(p + "cents"));
    return (st >= 0 ? "+" : "") + juce::String(st) + " st " + (ct >= 0 ? "+" : "") + juce::String(ct) + " ct";
}

juce::String OscPanel::noteText(int osc) const
{
    const juce::String p = "dd.osc" + juce::String(static_cast<int>(idx(osc)) + 1) + ".";
    const double n = std::round(static_cast<double>(value("dd.global.root")) + value(p + "semitones")
                                + static_cast<double>(value(p + "cents")) / 100.0);
    return n >= 0.0 && n <= 127.0 ? noteName(static_cast<int>(n)) : juce::String("-");
}

juce::String OscPanel::playedText(int osc) const
{
    const auto& s = strips_[idx(osc)];
    const juce::String p = "dd.osc" + juce::String(static_cast<int>(idx(osc)) + 1) + ".";
    if (s.playedNote < 0 || juce::roundToInt(value(p + "mode")) == 0)
        return {};
    return noteName(s.playedNote);
}

void OscPanel::setPlayedNote(int osc, int midiNote)
{
    strips_[idx(osc)].playedNote = midiNote >= 0 && midiNote <= 127 ? midiNote : -1;
}

void OscPanel::refresh()
{
    for (int o = 0; o < kNumOsc; ++o)
    {
        auto& s = strips_[idx(o)];
        const int mode = juce::roundToInt(value("dd.osc" + juce::String(o + 1) + ".mode"));
        for (int k = 0; k < 3; ++k)
            s.mode[idx(k)]->setToggleState(k == mode, juce::dontSendNotification);
        s.pitch.setText(pitchText(o), juce::dontSendNotification);
        s.note.setText(noteText(o), juce::dontSendNotification);
        s.played.setText(playedText(o), juce::dontSendNotification);
        s.played.setVisible(mode != 0);
    }
}

void OscPanel::paint(juce::Graphics& g)
{
    for (const auto& s : strips_)
    {
        const auto r = s.name.getBounds().getUnion(s.sliders[5]->getBounds()).expanded(3, 2);
        g.setColour(panel::kStrip);
        g.fillRect(r);
        g.setColour(panel::kEdge);
        g.drawRect(r, 1);
    }
}

void OscPanel::resized()
{
    // Each strip is two lines: waveform/mode/mute/readouts on top, the six captioned sliders below. The
    // lower line never gets less than a captioned slider needs; the upper one takes the rest.
    const int gap = getHeight() >= 320 ? 6 : 3;
    const int stripH = (getHeight() - gap * (kNumOsc - 1)) / kNumOsc;
    constexpr int pad = 2;
    const int inner = stripH - 2 * pad;
    const int line2 = std::max(ParamSlider::kMinHeight, inner - std::clamp((inner - 3) * 2 / 5, 17, 30) - 1);
    const int line1 = std::max(8, inner - line2 - 1);
    for (int o = 0; o < kNumOsc; ++o)
    {
        auto& s = strips_[idx(o)];
        auto area = juce::Rectangle<int>(4, o * (stripH + gap) + pad, getWidth() - 8, inner);
        auto top = area.removeFromTop(line1);
        area.removeFromTop(1);

        s.name.setBounds(top.removeFromLeft(kCaptionW));
        s.wave->setBounds(top.removeFromLeft(86));
        top.removeFromLeft(gap);
        for (int m = 0; m < 3; ++m)
            s.mode[idx(m)]->setBounds(top.removeFromLeft(44).reduced(1, 0));
        top.removeFromLeft(gap);
        s.mute->setBounds(top.removeFromLeft(46));
        top.removeFromLeft(gap);
        s.pitch.setBounds(top.removeFromLeft(110));
        top.removeFromLeft(3);
        s.note.setBounds(top.removeFromLeft(48));
        top.removeFromLeft(3);
        s.played.setBounds(top.removeFromLeft(48));

        std::vector<juce::Component*> items;
        for (auto& sl : s.sliders)
            items.push_back(sl.get());
        layoutGrid(area, items, 6, area.getHeight(), 6);
    }
}

} // namespace dd::ui
