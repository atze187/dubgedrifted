#pragma once
#include <algorithm>
#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/Engine.h"
#include "plugin/ui/ModScope.h"

namespace dd::ui {

// Modulation strip of the Performance view: one tile per ACTIVE source, i.e. one that a live matrix slot
// uses as its source or its amount modulator. A tile has the source name, a mini curve (ModScope, last
// five seconds) and the current value. Sources without a routing get no tile (the strip then says so),
// the tiles share the width. The sources are the 11 outputs of Engine::Meter: LFO 1-4, Drift 1-4,
// Random 1-2, Envelope. Fed from the view's timer only while the view shows.
class ModStrip final : public juce::Component
{
public:
    static constexpr int kNumTiles = 11;

    explicit ModStrip(juce::AudioProcessorValueTreeState& apvts);

    // active[i]: tile i has a live routing. Only active tiles get new curve points.
    // Slow sources (period over ModScope::kDotPeriodSeconds) show a position dot instead of a trace.
    void feed(const Engine::Meter& meter, const std::array<bool, kNumTiles>& active, double dtSeconds);

    int activeCount() const;
    bool tileShown(int i) const { return i >= 0 && i < kNumTiles && active_[static_cast<std::size_t>(i)]; }
    juce::String valueText(int i) const; // "+0.50", empty for an inactive tile
    static juce::String tileName(int i);
    ModScope& scope(int i) { return scopes_[static_cast<std::size_t>(std::clamp(i, 0, kNumTiles - 1))]; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void layoutTiles();

    juce::AudioProcessorValueTreeState& apvts_;
    std::array<ModScope, kNumTiles> scopes_;
    std::array<bool, kNumTiles> active_{};
    std::array<float, kNumTiles> value_{};
    std::array<juce::Rectangle<int>, kNumTiles> tiles_;
};

} // namespace dd::ui
