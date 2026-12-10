#pragma once
#include <cstdint>
#include "engine/Rng.h"

namespace dd {

enum class Waveform { Sine, Triangle, Saw, Square, Noise };

struct Stereo
{
    float l = 0.0f;
    float r = 0.0f;
};

constexpr float kMaxPhaseOffset = 2.094f; // 120 degrees in radians

class Oscillator
{
public:
    void prepare(double sampleRate, std::uint32_t seed);
    void resetPhase() { phase_ = 0.0; }
    // Phase offset of the right channel in radians, clamped to 0..2.094.
    void setPhaseOffset(float radians);
    // shape 0..1 blends Sine -> Triangle -> Saw -> Square. With base == Noise, shape is the
    // colour instead (low-pass, 0 = dark, 1 = white). For the other base values the blend
    // alone decides the waveform. One call advances one sample.
    Stereo process(Waveform base, float shape, float freqHz);

private:
    double sampleRate_ = 44100.0;
    double phase_ = 0.0;
    double offset_ = 0.0; // cycles
    Rng rngL_{1};
    Rng rngR_{2};
    float lpL_ = 0.0f;
    float lpR_ = 0.0f;
};

} // namespace dd
