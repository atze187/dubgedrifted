#pragma once
#include <cstdint>
#include "engine/fx/FdnTank.h"

namespace dd {

// FDN-Hall (8 Linien, Hadamard), liefert nur das Wet-Signal, mix skaliert es (mix 0 = exakt Stille).
// Normierung: im eingeschwungenen Zustand kommt weißes Rauschen bei mix 1 mit etwa Eingangs-RMS heraus
// (Leistungsverstärkung des gedämpften Kammfilters wie im dubcycling-Reverb, siehe FdnTank::normGain).
// Der Normierungs-Gain wirkt am Tank-Eingang (lineares System: gleicher eingeschwungener Pegel), damit
// Decay-/Size-Änderungen die bereits klingende Fahne nicht umskalieren; mix wirkt am Ausgang.
// decay ist RT60 in Sekunden (bei tiefen Frequenzen, die Dämpfung verkürzt die Höhen).
// setParams wird auf dem 16-Sample-Raster aufgerufen. Decay, Dämpfung, Mix und Wet-Gain laufen ab
// jedem Aufruf linear über 16 Samples zum Ziel (pro Sample fortgeschrieben, über process-Aufrufe
// getragen, daher blockgrößen-unabhängig). size gleitet stattdessen über die Längen-Gleitung des
// Tanks (0,1 s), damit Größenänderungen nicht knacken. Der erste Aufruf nach prepare/reset übernimmt
// sofort, nicht-endliche Werte behalten den vorigen Wert.
class FdnReverb
{
public:
    void prepare(double sampleRate, std::uint32_t seed);
    // size 0..1, decay 0,1..60 s, damping 0..1, mix 0..1
    void setParams(float size, float decay, float damping, float mix);
    void setFreeze(bool on) { tank_.setFreeze(on); }
    void process(float* l, float* r, int n);
    void reset();

private:
    static constexpr int kRampSamples = 16;

    struct Params
    {
        float decayK, dampA, mix, wet;
    };

    void advanceRamp();

    FdnTank tank_;
    double sampleRate_ = 48000.0;
    float size_ = 0.5f, decay_ = 3.0f, damping_ = 0.3f, mix_ = 0.0f;
    Params target_ { 0.0f, 1.0f, 0.0f, 0.0f };
    Params start_ = target_;
    Params cur_ = target_;
    int rampPos_ = kRampSamples;
    bool haveParams_ = false;
};

} // namespace dd
