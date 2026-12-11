#pragma once
#include "engine/fx/Bitcrush.h"
#include "engine/fx/Resonator.h"
#include "engine/fx/Saturator.h"

namespace dd {

// Texture-Block: Saturation -> Resonator -> Bitcrush -> Block-Mix (Dry/Wet über alles).
// setParams wird auf dem 16-Sample-Raster der Engine aufgerufen. Alle Parameter laufen ab jedem
// Aufruf linear über genau 16 Samples zum neuen Ziel (wie FilterBlock); der Rampenzustand wird
// pro Sample fortgeschrieben und über process-Aufrufe getragen, das Ergebnis ist daher
// bit-identisch unabhängig von der Blockgröße. Der erste Aufruf nach prepare übernimmt sofort,
// nicht-endliche Werte behalten den vorigen Zielwert. mix = 0 lässt den Eingang unberührt.
class TextureBlock
{
public:
    void prepare(double sampleRate);
    // satAmount 0..1, resFreqHz 20..0,49*sr, resFeedback 0..0,98, bitDepth 1..16,
    // crushRate 1..64 (Bruchteile), crushMix 0..1, mix 0..1
    void setParams(float satAmount, float resFreqHz, float resFeedback, float bitDepth,
                   float crushRate, float crushMix, float mix);
    void process(float* l, float* r, int n);
    void reset();

private:
    static constexpr int kRampSamples = 16;

    struct Params
    {
        float sat, resFreq, resFeedback, bits, rate, crushMix, mix;
    };

    void advanceRamp();

    Saturator satL_, satR_;
    Resonator resL_, resR_;
    Bitcrush crush_;
    double sampleRate_ = 44100.0;
    Params target_ { 0.0f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f, 1.0f };
    Params start_ = target_;
    Params cur_ = target_;
    int rampPos_ = kRampSamples;
    bool haveParams_ = false;
};

} // namespace dd
