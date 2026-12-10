#include "engine/ModMatrix.h"
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace dd {

namespace {

constexpr int kNumTargets = static_cast<int>(Target::Count);
constexpr int kNumSources = static_cast<int>(Source::Count);

struct TargetInfo
{
    const char* name;
    int group;
    float range;
};

constexpr int kOsc = 0, kFilter = 1, kTexture = 2, kDelay = 3, kReverb = 4, kShimmer = 5, kOutput = 6, kMod = 7;

// Reihenfolge exakt wie enum Target.
constexpr TargetInfo kInfo[] = {
    {"Osc 1 Pitch", kOsc, 24.0f}, {"Osc 1 Fine Tune", kOsc, 100.0f}, {"Osc 1 Level", kOsc, 1.0f},
    {"Osc 1 Pan", kOsc, 1.0f}, {"Osc 1 Stereo Width", kOsc, 1.0f}, {"Osc 1 Wave Shape", kOsc, 1.0f},
    {"Osc 2 Pitch", kOsc, 24.0f}, {"Osc 2 Fine Tune", kOsc, 100.0f}, {"Osc 2 Level", kOsc, 1.0f},
    {"Osc 2 Pan", kOsc, 1.0f}, {"Osc 2 Stereo Width", kOsc, 1.0f}, {"Osc 2 Wave Shape", kOsc, 1.0f},
    {"Osc 3 Pitch", kOsc, 24.0f}, {"Osc 3 Fine Tune", kOsc, 100.0f}, {"Osc 3 Level", kOsc, 1.0f},
    {"Osc 3 Pan", kOsc, 1.0f}, {"Osc 3 Stereo Width", kOsc, 1.0f}, {"Osc 3 Wave Shape", kOsc, 1.0f},
    {"Osc 4 Pitch", kOsc, 24.0f}, {"Osc 4 Fine Tune", kOsc, 100.0f}, {"Osc 4 Level", kOsc, 1.0f},
    {"Osc 4 Pan", kOsc, 1.0f}, {"Osc 4 Stereo Width", kOsc, 1.0f}, {"Osc 4 Wave Shape", kOsc, 1.0f},

    {"Filter Cutoff", kFilter, 5.0f}, {"Filter Resonance", kFilter, 1.0f},
    {"Filter Drive", kFilter, 1.0f}, {"Filter Mix", kFilter, 1.0f},

    {"Texture Saturation Amount", kTexture, 1.0f}, {"Texture Resonator Frequency", kTexture, 4.0f},
    {"Texture Resonator Feedback", kTexture, 1.0f}, {"Texture Bit Depth", kTexture, 15.0f},
    {"Texture Crush Rate", kTexture, 63.0f}, {"Texture Crush Mix", kTexture, 1.0f},
    {"Texture Mix", kTexture, 1.0f},

    {"Delay Time", kDelay, 2.0f}, {"Delay Feedback", kDelay, 1.0f}, {"Delay Wet/Dry", kDelay, 1.0f},
    {"Delay Filter", kDelay, 1.0f}, {"Delay Mod Depth", kDelay, 1.0f},

    {"Reverb Size", kReverb, 1.0f}, {"Reverb Decay", kReverb, 1.0f},
    {"Reverb Damping", kReverb, 1.0f}, {"Reverb Mix", kReverb, 1.0f},

    {"Shimmer Amount", kShimmer, 1.0f}, {"Shimmer Mix", kShimmer, 1.0f},
    {"Shimmer Feedback", kShimmer, 1.0f}, {"Shimmer Pitch Shift", kShimmer, 12.0f},
    {"Shimmer Diffusion", kShimmer, 1.0f}, {"Shimmer Tone", kShimmer, 1.0f},

    {"Output Pan", kOutput, 1.0f}, {"Output Width", kOutput, 1.0f}, {"Output Volume", kOutput, 24.0f},

    {"LFO 1 Rate", kMod, 4.0f}, {"LFO 1 Depth", kMod, 1.0f}, {"LFO 1 Phase", kMod, 1.0f},
    {"LFO 2 Rate", kMod, 4.0f}, {"LFO 2 Depth", kMod, 1.0f}, {"LFO 2 Phase", kMod, 1.0f},
    {"LFO 3 Rate", kMod, 4.0f}, {"LFO 3 Depth", kMod, 1.0f}, {"LFO 3 Phase", kMod, 1.0f},
    {"LFO 4 Rate", kMod, 4.0f}, {"LFO 4 Depth", kMod, 1.0f}, {"LFO 4 Phase", kMod, 1.0f},
    {"Drift 1 Rate", kMod, 4.0f}, {"Drift 1 Range", kMod, 1.0f},
    {"Drift 2 Rate", kMod, 4.0f}, {"Drift 2 Range", kMod, 1.0f},
    {"Drift 3 Rate", kMod, 4.0f}, {"Drift 3 Range", kMod, 1.0f},
    {"Drift 4 Rate", kMod, 4.0f}, {"Drift 4 Range", kMod, 1.0f},
};
static_assert(sizeof(kInfo) / sizeof(kInfo[0]) == static_cast<std::size_t>(kNumTargets),
              "kInfo muss alle Ziele in Enum-Reihenfolge enthalten");

constexpr const char* kGroupNames[kNumTargetGroups] = {
    "Oscillators", "Filter", "Texture", "Delay", "Reverb", "Shimmer", "Output", "Modulators"};

bool validTarget(Target t) { return static_cast<int>(t) >= 0 && static_cast<int>(t) < kNumTargets; }

// Quelle ist von Natur aus bipolar (-1..+1)?
bool isBipolarSource(Source s)
{
    const int i = static_cast<int>(s);
    return (i >= static_cast<int>(Source::Lfo1) && i <= static_cast<int>(Source::Random2))
        || s == Source::PitchBend;
}

float sanitize(float v) { return std::isfinite(v) ? v : 0.0f; }

} // namespace

const char* targetName(Target t) { return validTarget(t) ? kInfo[static_cast<int>(t)].name : "None"; }
int targetGroup(Target t) { return validTarget(t) ? kInfo[static_cast<int>(t)].group : -1; }
float targetRange(Target t) { return validTarget(t) ? kInfo[static_cast<int>(t)].range : 1.0f; }
const char* targetGroupName(int group)
{
    return (group >= 0 && group < kNumTargetGroups) ? kGroupNames[group] : "";
}

void ModMatrix::setSlot(int i, const ModSlot& s)
{
    if (i >= 0 && i < kNumSlots)
        slots_[static_cast<std::size_t>(i)] = s;
}

const ModSlot& ModMatrix::slot(int i) const
{
    return slots_[static_cast<std::size_t>(std::clamp(i, 0, kNumSlots - 1))];
}

void ModMatrix::setGroupEnabled(int group, bool enabled)
{
    if (group >= 0 && group < static_cast<int>(groupOn_.size()))
        groupOn_[static_cast<std::size_t>(group)] = enabled;
}

void ModMatrix::evaluate(const SourceValues& in, TargetValues& out) const
{
    for (int i = 0; i < kNumSlots; ++i)
    {
        const ModSlot& s = slots_[static_cast<std::size_t>(i)];
        if (!s.on || !groupOn_[static_cast<std::size_t>(i / kSlotsPerGroup)])
            continue;
        const int src = static_cast<int>(s.source);
        const int tgt = static_cast<int>(s.target);
        if (src <= 0 || src >= kNumSources || tgt < 0 || tgt >= kNumTargets)
            continue; // None, Count oder ungueltig: ignorieren

        float v = sanitize(in[static_cast<std::size_t>(src)]);
        if (s.bipolarSource && !isBipolarSource(s.source))
            v = 2.0f * v - 1.0f;

        float factor = 1.0f;
        const int am = static_cast<int>(s.amountMod);
        if (am > 0 && am < kNumSources)
        {
            float a = sanitize(in[static_cast<std::size_t>(am)]);
            if (isBipolarSource(s.amountMod))
                a = (a + 1.0f) * 0.5f; // bipolar -> 0..1
            factor = std::clamp(a, 0.0f, 1.0f);
        }
        out[static_cast<std::size_t>(tgt)] += s.amount * factor * v;
    }
}

} // namespace dd
