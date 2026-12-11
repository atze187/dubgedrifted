#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dd {

// Granularer Pitch Shifter: zwei Lesezeiger in einem Ringpuffer, um ein halbes Fenster versetzt,
// jeder mit sin^2-Fenster (Summe der Gewichte immer 1). Die Lesezeiger wandern mit (ratio - 1)
// Samples pro Sample; gesprungen wird nur dort, wo das Fenster 0 ist. Fenster 40 ms.
// Interne Latenz etwa 20 ms (dem Host wird keine gemeldet, der Shifter läuft im Shimmer-Feedback).
// Bei 0 Halbtönen stehen die Zeiger still: der Ausgang ist der um die feste Latenz verzögerte
// Eingang (Gewicht des ersten Zeigers >= 0,976). Der Seed bestimmt den Start-Versatz der Grains.
class PitchShifter
{
public:
    void prepare(double sampleRate, std::uint32_t seed);
    // -24..+24 Halbtöne, nicht-endlich: vorheriger Wert
    void setSemitones(float semitones);
    void process(const float* in, float* out, int n);
    float processSample(float x);
    void reset();

private:
    float read(float delaySamples) const;

    std::vector<float> buf_;
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
    float window_ = 1920.0f;
    float semitones_ = 12.0f;
    float step_ = 0.0f; // Phasenschritt pro Sample: (ratio - 1) / window
    float phase_ = 0.5f;
    float phaseInit_ = 0.5f;
};

} // namespace dd
