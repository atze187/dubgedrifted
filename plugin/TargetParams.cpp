#include "plugin/TargetParams.h"
#include <array>
#include <map>

namespace dd {

namespace {

constexpr int kOscTargetsPerOsc = 6;
constexpr int kNumOsc = 4;
constexpr int kNumFxTargets = static_cast<int>(Target::Lfo1Rate) - static_cast<int>(Target::FilterCutoff);

// Parameter-ID-Suffix je Oszillator-Ziel (Pitch, Fine Tune, Level, Pan, Stereo Width, Wave Shape).
constexpr const char* kOscSuffix[kOscTargetsPerOsc] = {"semitones", "cents", "level", "pan", "width", "shape"};
constexpr const char* kLfoSuffix[3] = {"rate", "depth", "phase"};
constexpr const char* kDriftSuffix[2] = {"rate", "range"};

// Effektziele in der Reihenfolge von enum Target (Filter .. Output).
constexpr const char* kFxIds[kNumFxTargets] = {
    "dd.filter.cutoff", "dd.filter.resonance", "dd.filter.drive", "dd.filter.mix",
    "dd.texture.saturation", "dd.texture.resonatorFreq", "dd.texture.resonatorFeedback", "dd.texture.bitDepth",
    "dd.texture.crushRate", "dd.texture.crushMix", "dd.texture.mix",
    "dd.delay.time", "dd.delay.feedback", "dd.delay.mix", "dd.delay.tone", "dd.delay.wow",
    "dd.reverb.size", "dd.reverb.decay", "dd.reverb.damping", "dd.reverb.mix",
    "dd.shimmer.amount", "dd.shimmer.mix", "dd.shimmer.feedback", "dd.shimmer.pitch", "dd.shimmer.diffusion",
    "dd.shimmer.tone",
    "dd.output.pan", "dd.output.width", "dd.output.volume",
};

} // namespace

juce::String targetParamId(Target t)
{
    const int i = static_cast<int>(t);
    if (i < 0 || i >= static_cast<int>(Target::Count))
        return {};
    if (i < static_cast<int>(Target::FilterCutoff))
        return "dd.osc" + juce::String(i / kOscTargetsPerOsc + 1) + "." + kOscSuffix[i % kOscTargetsPerOsc];
    if (i < static_cast<int>(Target::Lfo1Rate))
        return kFxIds[i - static_cast<int>(Target::FilterCutoff)];
    if (i < static_cast<int>(Target::Drift1Rate))
    {
        const int k = i - static_cast<int>(Target::Lfo1Rate);
        return "dd.lfo" + juce::String(k / 3 + 1) + "." + kLfoSuffix[k % 3];
    }
    const int k = i - static_cast<int>(Target::Drift1Rate);
    return "dd.drift" + juce::String(k / 2 + 1) + "." + kDriftSuffix[k % 2];
}

std::optional<Target> paramIdTarget(const juce::String& paramId)
{
    static const std::map<juce::String, Target> byId = [] {
        std::map<juce::String, Target> m;
        for (int i = 0; i < static_cast<int>(Target::Count); ++i)
            m.emplace(targetParamId(static_cast<Target>(i)), static_cast<Target>(i));
        return m;
    }();
    const auto it = byId.find(paramId);
    if (it == byId.end())
        return std::nullopt;
    return it->second;
}

} // namespace dd
