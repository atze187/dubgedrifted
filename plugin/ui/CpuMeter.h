#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace dd::ui {

// LCD readout of the processor load in percent of one core (0..100). Polls its source from a UI
// timer so the number does not flicker; the timer stops in the destructor.
class CpuMeter final : public juce::Label, private juce::Timer
{
public:
    CpuMeter();
    ~CpuMeter() override;

    // Source returns the load in percent. Empty stops polling. Polls once right away.
    void setSource(std::function<float()> source);
    // Polls the source once (no-op without a source).
    void refresh();
    // Shows a load directly; clamped to 0..100, non-finite counts as 0.
    void setLoadPercent(float percent);
    float percent() const { return percent_; }

private:
    void timerCallback() override;

    std::function<float()> source_;
    float percent_ = 0.0f;
};

} // namespace dd::ui
