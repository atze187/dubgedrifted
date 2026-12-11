#pragma once
#include <cstdint>
#include "engine/Rng.h"
#include "engine/Sync.h"

namespace dd {

// Zufallsquelle (spec 4.1, Random): Sample & Hold (gestuft) oder Slew (geglaettet).
// Takt per Hz oder Tempo Sync, optional per trigger() sofort neuer Wert. Ausgang -1..+1.
// Echtzeitfest: keine Allokation, keine Locks, alles pro Sample.
class RandomSource
{
public:
    static constexpr float kMinRateHz = 0.01f;
    static constexpr float kMaxRateHz = 200.0f;
    static constexpr float kMinSlewTime = 0.001f; // Sekunden, damit Slew nie springt
    static constexpr float kMaxSlewTime = 10.0f;

    void prepare(double sampleRate, std::uint32_t seed);
    // Nicht endliche Werte werden ignoriert (voriger gueltiger Wert bleibt), der Rest begrenzt.
    void setParams(bool slew, float rateHz, bool tempoSync, SyncDivision div, float slewTime);
    // Erzwingt sofort einen neuen Zielwert und startet den Takt neu.
    void trigger();
    // bpm <= 0 oder nicht endlich: Tempo Sync faellt auf die freie Rate in Hz zurueck.
    float process(double bpm);

private:
    void drawNext();

    double sr_ = 48000.0;
    bool slew_ = false, tempoSync_ = false;
    float rateHz_ = 1.0f, slewTime_ = 0.1f;
    SyncDivision div_{9};
    double phase_ = 0.0; // Takt 0..1
    float target_ = 0.0f;
    float value_ = 0.0f;
    Rng rng_{1};
    double slewCoeff_ = 0.0;
    float slewCoeffTime_ = -1.0f; // Slew-Zeit, fuer die slewCoeff_ gilt (exp nur bei Aenderung)
};

} // namespace dd
