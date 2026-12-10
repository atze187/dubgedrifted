#pragma once
#include "engine/fx/SvFilter.h"

namespace dd {

// Filter-Block: Drive (tanh vor dem Filter) -> SVF -> Dry/Wet-Mix.
// setParams wird auf dem 16-Sample-Raster der Engine aufgerufen. Alle Parameter
// laufen ab jedem Aufruf linear über genau 16 Samples zum neuen Ziel. Der Rampenzustand
// wird pro Sample fortgeschrieben und über process-Aufrufe getragen; das Ergebnis hängt
// daher nicht von der Blockgröße ab. Koeffizienten (tan/pow) werden pro Sample
// neu berechnet, solange die Rampe läuft (bewusste Wahl: chunk-unabhängig und einfach).
class FilterBlock
{
public:
    void prepare(double sampleRate);
    void setParams(float cutoffHz, float resonance, float type, float drive, float mix);
    void process(float* l, float* r, int n);
    void reset();

private:
    static constexpr int kRampSamples = 16;

    struct Params
    {
        float cutoff, resonance, type, drive, mix;
    };

    void advanceRamp();

    SvFilter filter_;
    double sampleRate_ = 44100.0;
    Params target_ { 20000.0f, 0.0f, 0.0f, 0.0f, 1.0f };
    Params start_ = target_;
    Params cur_ = target_;
    int rampPos_ = kRampSamples; // == kRampSamples: Rampe beendet
    bool haveParams_ = false;
};

} // namespace dd
