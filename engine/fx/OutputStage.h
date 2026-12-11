#pragma once

namespace dd {

// Ausgangsstufe: Width (Mid/Side) -> Pan (Equal-Power-Balance) -> Volume.
// setParams wird auf dem 16-Sample-Raster aufgerufen; pan, width und volumeDb laufen linear über
// genau 16 Samples zum Ziel (pro Sample fortgeschrieben, blockgrößen-unabhängig). Der erste Aufruf
// nach prepare übernimmt sofort, nicht-endliche Werte behalten den vorherigen Zielwert.
// Bei pan 0, width 1, volume 0 dB ist die Stufe bit-exakt (Gains exakt 1, M/S wird übersprungen).
class OutputStage
{
public:
    void prepare(double sampleRate);
    // pan -1..1, width 0..2 (1 = unverändert, 0 = mono), volumeDb -60..+12 (-60 = stumm)
    void setParams(float pan, float width, float volumeDb);
    void process(float* l, float* r, int n);
    void reset() {}

private:
    static constexpr int kRampSamples = 16;

    struct Params
    {
        float pan, width, volumeDb;
    };

    void advanceRamp();
    void updateGains();

    Params target_ { 0.0f, 1.0f, 0.0f };
    Params start_ = target_;
    Params cur_ = target_;
    int rampPos_ = kRampSamples;
    bool haveParams_ = false;
    float gainL_ = 1.0f, gainR_ = 1.0f; // pan * volume
};

} // namespace dd
