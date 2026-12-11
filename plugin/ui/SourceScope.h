#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine/Engine.h"
#include "plugin/PluginState.h"
#include "plugin/ui/ModScope.h"

namespace dd::ui {

// Synced divisions use this tempo because the UI does not know the host tempo.
constexpr double kAssumedBpm = 120.0;

// Value of source i (0..10: LFO 1-4, Drift 1-4, Random 1-2, Envelope) in the engine meter.
float meterSourceValue(const Engine::Meter& m, int i);

// Feeds the scope of source i (index as above) with its meter value and derives the rest from the
// parameters: period (sync division / rate), the LFO shape curve for the position dot, no curve for
// Random and S&H, then advances the dot by dtSeconds. Shared by the mod panel and the Performance strip.
void feedSourceScope(ModScope& scope, int i, const Engine::Meter& meter, const juce::AudioProcessorValueTreeState& apvts,
                     double dtSeconds);

// A slot that takes part in the sound: switched on, its group on, source and destination set.
inline bool isLiveSlot(const PluginState& s, std::size_t i)
{
    const ModSlot& m = s.slots[i];
    return m.on && s.groupOn[i / kSlotsPerGroup] && m.source != Source::None && static_cast<int>(m.target) >= 0
        && static_cast<int>(m.target) < static_cast<int>(Target::Count);
}

} // namespace dd::ui
