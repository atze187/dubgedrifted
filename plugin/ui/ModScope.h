#pragma once
#include <array>
#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>

namespace dd::ui {

// Small scope of one modulation source: the last few seconds of its value (-1..1), fed from the UI
// timer through push(). When the source's period exceeds kDotPeriodSeconds a trace of a few seconds
// shows nothing useful, so the scope draws the source's curve over one period with a dot at the
// current position instead (the position is advanced by the UI from the period; the engine does not
// publish phases). Non-finite input is replaced by the last value, values are clamped to -1..1.
class ModScope final : public juce::Component
{
public:
    static constexpr double kDotPeriodSeconds = 30.0;
    static constexpr int kRateHz = 30;
    static constexpr int kHistorySeconds = 5;

    ModScope();

    void push(float value);
    int sampleCount() const { return count_; }
    int capacity() const { return static_cast<int>(ring_.size()); }
    float lastValue() const { return last_; }
    std::vector<float> snapshot() const; // oldest first

    // Period of the source in seconds; non-finite or <= 0 counts as unknown (no dot).
    void setPeriodSeconds(double seconds);
    bool usesPositionDot() const { return period_ > kDotPeriodSeconds; }
    // Position in the period, wraps to 0..1; non-finite counts as 0.
    void setPhase(float phase);
    void advance(double seconds); // moves the phase by seconds / period
    // Curve over one period for the dot mode (phase 0..1 -> -1..1); empty draws the dot at the last value.
    void setCurve(std::function<float(float)> curve) { curve_ = std::move(curve); }
    juce::Point<float> dotPosition() const; // local pixels

    void paint(juce::Graphics& g) override;

private:
    float yFor(float value) const;

    std::array<float, kRateHz * kHistorySeconds> ring_{};
    int head_ = 0; // next write position
    int count_ = 0;
    float last_ = 0.0f;
    double period_ = 0.0;
    float phase_ = 0.0f;
    std::function<float(float)> curve_;
};

} // namespace dd::ui
