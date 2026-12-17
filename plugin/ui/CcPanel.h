#pragma once
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"

namespace dd::ui {

// The CC page of the modulation panel: one row per CC slot (matrix sources "CC 1".."CC 8") with the
// assigned MIDI CC number, LEARN / CANCEL and CLEAR. The assignments live in PluginState and the running
// learn in the processor; refresh() takes both back (the Edit view timer calls it, a learn finishes on the
// audio thread). A learn that is still running when the page is destroyed (editor closed) is cancelled.
// The processor must outlive the panel.
class CcPanel final : public juce::Component
{
public:
    static constexpr int kNumSlots = kNumCcAssignments;

    explicit CcPanel(DubgedriftedProcessor& processor);
    ~CcPanel() override;

    void refresh();
    void refresh(const PluginState& s);

    juce::String readoutText(int slot) const { return row(slot).readout.getText(); }
    juce::TextButton& learnButton(int slot) { return row(slot).learn; }
    juce::TextButton& clearButton(int slot) { return row(slot).clear; }

    void resized() override;

private:
    struct Row
    {
        juce::Label name, readout;
        juce::TextButton learn, clear;
    };
    Row& row(int slot) { return rows_[static_cast<std::size_t>(juce::jlimit(0, kNumSlots - 1, slot))]; }
    const Row& row(int slot) const { return rows_[static_cast<std::size_t>(juce::jlimit(0, kNumSlots - 1, slot))]; }

    DubgedriftedProcessor& processor_;
    std::array<Row, kNumSlots> rows_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CcPanel)
};

} // namespace dd::ui
