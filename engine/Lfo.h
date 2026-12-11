#pragma once
#include <array>
#include <cstdint>
#include "engine/Rng.h"
#include "engine/Sync.h"

namespace dd {

// Formen (q = Phase 0..1, alle bipolar -1..+1):
//   Sine      sin(2 pi q)
//   Triangle  phasengleich zum Sinus: 0 -> +1 (q = 0,25) -> -1 (q = 0,75) -> 0
//   SawUp     2q - 1,  SawDown 1 - 2q,  Square +1 fuer q < 0,5, sonst -1
//   Random    geglaetteter Zufall: pro Zyklus ein neuer Zielwert, Kosinus-Uebergang
//   SampleHold pro Zyklus ein neuer, gehaltener Zufallswert
enum class LfoShape { Sine, Triangle, SawUp, SawDown, Square, Random, SampleHold };

struct LfoParams
{
    LfoShape shape = LfoShape::Sine;
    float rateHz = 1.0f; // frei: 0,001 bis 50 Hz (wird begrenzt)
    bool tempoSync = false;
    SyncDivision division{9}; // 1/4
    float depth = 1.0f;       // 0..1
    float phase = 0.0f;       // 0..1, Phasenversatz der Ausgabe
    bool retrigger = false;   // retrigger() wirkt nur, wenn gesetzt
    bool hostLock = false;
    float rateDrift = 0.0f, depthDrift = 0.0f, shapeDrift = 0.0f; // 0..1
};

struct HostTime
{
    bool valid = false;
    double bpm = 0.0;
    double ppqPosition = 0.0; // Viertelnoten seit Songanfang
    double seconds = 0.0;     // Transportposition in Sekunden
};

// LFO mit Tempo Sync, Host Lock und Relative Randomness (spec 4.2, 4.3).
// Echtzeitfest: keine Allokation, keine Locks; aller Zustand wird pro Sample
// fortgeschrieben, nichts haengt von der Blockgroesse ab.
class Lfo
{
public:
    static constexpr float kMinRateHz = 0.001f;
    static constexpr float kMaxRateHz = 50.0f;

    // Setzt den gesamten Laufzeitzustand zurueck (Phase 0, Drifts neutral) und
    // leitet die Zufallsstroeme aus seed ab. Die Parameter bleiben erhalten.
    void prepare(double sampleRate, std::uint32_t seed);
    void setParams(const LfoParams& p);
    // Setzt die Phase auf 0, wenn params.retrigger gesetzt ist; sonst wirkungslos.
    // Bei aktivem Host Lock mit gueltiger Transportzeit ebenfalls wirkungslos
    // (der Transport bestimmt die Phase).
    void retrigger();
    float process(const HostTime& host); // ein Sample, -1..+1 (nach Depth)

    // Zur Beobachtung (Tests, UI): Werte des zuletzt erzeugten Samples.
    double phase() const { return lastPhase_; } // ohne Phasenversatz params.phase
    float effectiveRateHz() const { return lastRateHz_; }
    float effectiveDepth() const { return lastDepth_; }

private:
    float shapeValue(double q, float morph);
    void updateDriftFilter(double baseRateHz);
    double nextDrift(int channel, bool used);
    void drawNextRandom();

    LfoParams p_;
    double sr_ = 48000.0;

    double phase_ = 0.0;     // Phase fuer das naechste Sample
    double lastPhase_ = 0.0;
    double lockOffset_ = 0.0; // gleitender Abstand zur Transportphase
    double glideDecay_ = 0.0;
    double bpm_ = 120.0;     // zuletzt gueltiges Tempo
    bool fresh_ = true;      // erstes Sample nach prepare/Retrigger: Host Lock rastet sofort ein
    bool lockedLast_ = false;
    bool freeLockLast_ = false; // letztes Sample: Host Lock mit freier Rate
    double freeTarget_ = 0.0;   // integrierte Transportphase bei freier Rate
    double lastSeconds_ = 0.0;
    float lastRateHz_ = 0.0f;
    float lastDepth_ = 0.0f;

    // Drift-Kanaele: 0 Rate, 1 Depth, 2 Shape
    std::array<std::array<double, 3>, 3> walk_{};
    double driftRateHz_ = -1.0;
    double driftCoeff_ = 0.0;
    double driftGain_ = 0.0;
    std::array<Rng, 3> driftRng_{Rng(1), Rng(2), Rng(3)};

    // Random / Sample & Hold
    Rng valueRng_{4};
    float prevValue_ = 0.0f;
    float curValue_ = 0.0f;
    double prevOutPhase_ = 0.0;
};

} // namespace dd
