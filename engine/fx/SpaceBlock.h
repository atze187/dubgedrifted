#pragma once
#include <array>
#include <cstdint>
#include "engine/fx/FdnReverb.h"
#include "engine/fx/ShimmerReverb.h"

namespace dd {

// Reverb + Shimmer als ein Block, parallel (Spec 3.5): der Eingang speist FdnReverb und ShimmerReverb
// getrennt, Ausgang = dry + reverbWet + shimmerWet. Dry bleibt immer auf Einheitspegel, die beiden
// Mix-Parameter skalieren nur die Wet-Zweige. Sind beide Wet-Signale exakt 0 (beide mix 0), bleibt
// der Eingang bit-identisch (auch das Vorzeichen einer Null).
// Freeze wirkt auf beide Tanks (Eingang stumm, Fahne gehalten).
// Intern wird in Stücken von kChunk Samples mit festen Puffern gearbeitet (keine Allokation in process).
class SpaceBlock
{
public:
    void prepare(double sampleRate, std::uint32_t seed);
    // size 0..1, decay 0,1..60 s, damping 0..1, mix 0..1
    void setReverb(float size, float decay, float damping, float mix);
    // amount 0..1, mix 0..1, feedback 0..0,95, semitones -24..24, diffusion 0..1, toneHz
    void setShimmer(float amount, float mix, float feedback, float semitones, float diffusion, float toneHz);
    void setFreeze(bool on);
    void process(float* l, float* r, int n);
    void reset();

private:
    static constexpr int kChunk = 64;
    FdnReverb reverb_;
    ShimmerReverb shimmer_;
    std::array<float, kChunk> revL_ {}, revR_ {}, shL_ {}, shR_ {};
};

} // namespace dd
