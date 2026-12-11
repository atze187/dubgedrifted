#pragma once
#include <cstdint>
#include "engine/Sync.h"
#include "engine/fx/TapeDelay.h"

namespace dd {

// Dub-Delay: TapeDelay (nur Wet) plus Tempo-Sync und Dry/Wet-Mix.
// Mix: out = in * (1 - wetDry) + wet * wetDry; die Delay-Schleife wird immer vom Eingang
// gespeist. wetDry == 0 laesst den Eingang bit-identisch durch, wetDry == 1 liefert nur Wet.
// setParams wird auf dem 16-Sample-Raster aufgerufen. Feedback, Tone, Wow und wetDry laufen
// ab jedem Aufruf linear ueber 16 Samples zum Ziel (pro Sample fortgeschrieben, ueber
// process-Aufrufe getragen, daher blockgroessen-unabhaengig). Die Zeit gleitet nur ueber das
// traege Tape-Glide (0,25 s); Tempoaenderungen laufen ebenfalls dort hindurch.
class DelayBlock
{
public:
    void prepare(double sampleRate, std::uint32_t seed);
    // time: freie Zeit in Sekunden; sync + gueltiges bpm: Notenwert aus syncSeconds, begrenzt auf die
    // maximale Delay-Zeit. feedback 0..1.1, tone01/wow/wetDry 0..1.
    void setParams(float timeSeconds, bool sync, SyncDivision div, double bpm,
                   float feedback, float tone01, float wow, float wetDry);
    void process(float* l, float* r, int n);
    void reset();

private:
    static constexpr int kRampSamples = 16;

    struct Params
    {
        float feedback, tone, wow, wetDry;
    };

    void advanceRamp();

    TapeDelay tape_;
    float timeSeconds_ = 0.5f;
    Params target_ { 0.0f, 1.0f, 0.0f, 0.0f };
    Params start_ = target_;
    Params cur_ = target_;
    int rampPos_ = kRampSamples; // == kRampSamples: Rampe beendet
    bool haveParams_ = false;
};

} // namespace dd
