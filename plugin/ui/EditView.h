#pragma once
#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/FxList.h"
#include "plugin/ui/FxPanel.h"
#include "plugin/ui/ModPanel.h"
#include "plugin/ui/OscPanel.h"

namespace dd::ui {

// Empty area reserved for the modulation matrix (task 21).
class MatrixPlaceholder final : public juce::Component
{
public:
    void paint(juce::Graphics& g) override;
};

// The content of the Edit view: oscillator strips top left, modulation source panel below them, the
// effect chain list with the panel of the selected block on the right, and the matrix placeholder at
// the bottom. A 30 Hz timer feeds the scopes from Processor::meterSnapshot() (atomics only) and keeps
// the effect list in step with the processor state (order and bypass live in PluginState, not in
// parameters). The processor must outlive the view.
class EditView final : public juce::Component, private juce::Timer
{
public:
    explicit EditView(DubgedriftedProcessor& processor);
    ~EditView() override;

    OscPanel& oscPanel() { return osc_; }
    FxList& fxList() { return fxList_; }
    FxPanel& fxPanel() { return fxPanel_; }
    ModPanel& modPanel() { return modPanel_; }
    MatrixPlaceholder& matrixArea() { return matrix_; }

    // Reads order and bypass from the processor state into the list (the timer does this too).
    void syncFromState();
    // One timer step (tests call it without a message loop).
    void tick();

    void resized() override;

private:
    void timerCallback() override { tick(); }

    DubgedriftedProcessor& processor_;
    OscPanel osc_;
    ModPanel modPanel_;
    FxList fxList_;
    FxPanel fxPanel_;
    MatrixPlaceholder matrix_;
    std::optional<FxBlock> selected_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditView)
};

} // namespace dd::ui
