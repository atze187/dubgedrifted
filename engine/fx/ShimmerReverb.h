#pragma once
#include <cstdint>
#include "engine/fx/FdnTank.h"
#include "engine/fx/PitchShifter.h"

namespace dd {

// Shimmer: eigener FDN-Hallzweig (feste Größe) mit Pitch Shifter im Feedback.
// Pro Sample: tankIn = x + inj; y = Tank(tankIn) * Normierung; s = PitchShift(y);
// inj = kInjMax * tanh(amount * reg * Tone-Tiefpass(s) / kInjMax) für das nächste Sample.
// reg senkt die Einspeisung, sobald die Hüllkurve des Tank-Ausgangs über einen festen Pegel steigt
// (Regelung statt reiner Begrenzung, da das verschobene Signal mit den Tank-Resonanzen korreliert).
// - feedback 0..0,95: Linien-Gain des Tanks pro Umlauf (bei mittlerer Linienlänge), bestimmt also,
//   wie lange der Tank (samt eingespeistem, verschobenem Signal) nachklingt.
// - amount 0..1: Pegel, mit dem das verschobene Signal wieder in den Tank gespeist wird. Jeder Umlauf
//   verschiebt erneut (Oktavkaskade). tanh begrenzt die Einspeisung, die Schleife bleibt beschränkt.
// - mix 0..1: Pegel des Shimmer-Zweigs am Ausgang (nur Wet, mix 0 = exakt Stille).
// - diffusion 0..1: Eingangsdiffusion des Tanks. toneHz: Tiefpass im Tank (Dämpfung) und im Rückweg.
// - semitones: Pitch Shift (-24..+24, Standard +12), L und R mit eigenen Shiftern.
// Parameter rampen wie FdnReverb über 16 Samples, erster Aufruf nach prepare/reset springt.
class ShimmerReverb
{
public:
    void prepare(double sampleRate, std::uint32_t seed);
    void setParams(float amount, float mix, float feedback, float semitones, float diffusion, float toneHz);
    void setFreeze(bool on) { tank_.setFreeze(on); }
    void process(float* l, float* r, int n);
    void reset();

private:
    static constexpr int kRampSamples = 16;

    struct Params
    {
        float amount, mix, decayK, dampA, diffusion, wet, semitones;
    };

    void advanceRamp();

    FdnTank tank_;
    PitchShifter psL_, psR_;
    double sampleRate_ = 48000.0;
    float amount_ = 0.5f, mix_ = 0.0f, feedback_ = 0.5f, semitones_ = 12.0f, diffusion_ = 0.7f, toneHz_ = 6000.0f;
    Params target_ { 0.0f, 0.0f, 0.0f, 1.0f, 0.5f, 0.0f, 12.0f };
    Params start_ = target_;
    Params cur_ = target_;
    float appliedSemitones_ = 12.0f;
    float injL_ = 0.0f, injR_ = 0.0f;
    float toneL_ = 0.0f, toneR_ = 0.0f;
    float env_ = 0.0f;                          // Hüllkurve des Tank-Ausgangs (Regelung im Rückweg)
    float regAttack_ = 1.0f, regRelease_ = 1.0f;
    int rampPos_ = kRampSamples;
    bool haveParams_ = false;
};

} // namespace dd
