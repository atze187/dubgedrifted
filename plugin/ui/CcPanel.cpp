#include "plugin/ui/CcPanel.h"
#include <algorithm>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

CcPanel::CcPanel(DubgedriftedProcessor& processor) : processor_(processor)
{
    for (int s = 0; s < kNumSlots; ++s)
    {
        auto& r = row(s);
        r.name.setText("CC " + juce::String(s + 1), juce::dontSendNotification);
        r.name.setFont(panel::mono(10.0f, true));
        r.name.setColour(juce::Label::textColourId, panel::kText);
        r.name.setBorderSize(juce::BorderSize<int>(0));
        addAndMakeVisible(r.name);

        panel::styleLcd(r.readout, panel::kAmber);
        r.readout.setBorderSize(juce::BorderSize<int>(0, 2, 0, 2));
        addAndMakeVisible(r.readout);

        r.learn.onClick = [this, s] {
            if (processor_.learningSlot() == s)
                processor_.cancelLearn();
            else
                processor_.requestLearn(s);
            refresh();
        };
        addAndMakeVisible(r.learn);

        r.clear.setButtonText("CLEAR");
        r.clear.setTooltip("Remove the MIDI CC from this slot");
        r.clear.onClick = [this, s] {
            processor_.clearCcAssignment(s);
            refresh();
        };
        addAndMakeVisible(r.clear);
    }
    refresh();
}

CcPanel::~CcPanel()
{
    // Nobody could see (or end) a learn without the editor, and it would grab some later controller move.
    if (processor_.learningSlot() >= 0)
        processor_.cancelLearn();
}

void CcPanel::refresh() { refresh(processor_.getPluginState()); }

void CcPanel::refresh(const PluginState& s)
{
    const int learning = processor_.learningSlot();
    for (int i = 0; i < kNumSlots; ++i)
    {
        auto& r = row(i);
        const int cc = s.ccAssignments[static_cast<std::size_t>(i)];
        const bool waiting = i == learning;
        r.readout.setText(waiting ? juce::String("WAITING") : cc != 0 ? "MIDI " + juce::String(cc) : juce::String("---"),
                          juce::dontSendNotification);
        r.readout.setColour(juce::Label::textColourId, waiting ? panel::kAccent : cc != 0 ? panel::kAmber : panel::kDim);
        r.learn.setButtonText(waiting ? "CANCEL" : "LEARN");
        r.learn.setTooltip(waiting ? "Stop waiting for a MIDI CC"
                                   : "Assign the next incoming MIDI CC to the matrix source CC " + juce::String(i + 1));
        r.learn.setToggleState(waiting, juce::dontSendNotification);
        r.clear.setEnabled(cc != 0);
    }
}

void CcPanel::resized()
{
    constexpr int rowsPerColumn = kNumSlots / 2;
    constexpr int columnGap = 16, gap = 4, rowGap = 3;
    constexpr int nameW = 28, learnW = 56, clearW = 48;
    const auto area = getLocalBounds();
    const int columnW = (area.getWidth() - columnGap) / 2;
    const int rowH = std::min(24, (area.getHeight() - (rowsPerColumn - 1) * rowGap) / rowsPerColumn);
    for (int s = 0; s < kNumSlots; ++s)
    {
        juce::Rectangle<int> r((s / rowsPerColumn) * (columnW + columnGap), (s % rowsPerColumn) * (rowH + rowGap),
                               columnW, rowH);
        auto& w = row(s);
        w.name.setBounds(r.removeFromLeft(nameW));
        r.removeFromLeft(gap);
        w.clear.setBounds(r.removeFromRight(clearW));
        r.removeFromRight(gap);
        w.learn.setBounds(r.removeFromRight(learnW));
        r.removeFromRight(gap);
        w.readout.setBounds(r.withWidth(std::min(r.getWidth(), 120)));
    }
}

} // namespace dd::ui
