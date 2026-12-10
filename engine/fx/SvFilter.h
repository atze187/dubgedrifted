#pragma once

namespace dd {

// Zustandsvariabler Filter (TPT, Zavalishin), 12 dB, stereo (ein Zustand je Kanal).
// Der Typ-Regler 0..1 blendet stufenlos LP (0) -> BP (1/3) -> HP (2/3) -> Notch (1).
// Notch = LP + HP aus demselben SVF.
class SvFilter
{
public:
    void prepare(double sampleRate);
    void reset();
    void setParams(float cutoffHz, float resonance, float type);
    // Nur die Mischgewichte (kein tan()); günstig genug für pro-Sample-Aufrufe.
    void setTypeWeights(float type);
    float process(float x, int channel);

private:
    double sampleRate_ = 44100.0;
    float g_ = 0.0f, k_ = 2.0f, a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f;
    float wLp_ = 1.0f, wBp_ = 0.0f, wHp_ = 0.0f;
    float ic1_[2] {};
    float ic2_[2] {};
};

} // namespace dd
