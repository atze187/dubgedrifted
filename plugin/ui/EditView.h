#pragma once
#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/FxList.h"
#include "plugin/ui/FxPanel.h"
#include "plugin/ui/MatrixPanel.h"
#include "plugin/ui/ModPanel.h"
#include "plugin/ui/OscPanel.h"

namespace dd::ui {

// The content of the Edit view: oscillator strips top left, modulation source panel below them, the
// effect chain list with the panel of the selected block on the right, and the modulation matrix at
// the bottom. A 30 Hz timer feeds the scopes from Processor::meterSnapshot() (atomics only) and keeps
// the effect list and the matrix in step with the processor state (order, bypass and the matrix slots
// live in PluginState, not in parameters) and lights the modulated-value stripe of the sliders whose
// parameter is a routed matrix target (Engine::Meter::targetMod). The processor must outlive the view.
class EditView final : public juce::Component, private juce::Timer
{
public:
    explicit EditView(DubgedriftedProcessor& processor);
    ~EditView() override;

    OscPanel& oscPanel() { return osc_; }
    FxList& fxList() { return fxList_; }
    FxPanel& fxPanel() { return fxPanel_; }
    ModPanel& modPanel() { return modPanel_; }
    MatrixPanel& matrixPanel() { return matrix_; }

    // Reads order and bypass from the processor state into the list (the timer does this too).
    void syncFromState();
    // One timer step (tests call it without a message loop).
    void tick();

    void resized() override;

private:
    void timerCallback() override { tick(); }
    void syncFromState(const PluginState& s);
    void feedStripes(const PluginState& s, const Engine::Meter& meter);

    DubgedriftedProcessor& processor_;
    OscPanel osc_;
    ModPanel modPanel_;
    FxList fxList_;
    FxPanel fxPanel_;
    MatrixPanel matrix_;
    std::optional<FxBlock> selected_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditView)
};

} // namespace dd::ui
