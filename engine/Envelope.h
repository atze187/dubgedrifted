#pragma once

namespace dd {

// Zeiten in Sekunden, sustain als Pegel 0..1.
struct EnvParams
{
    float attack = 0.005f;
    float hold = 0.0f;
    float decay = 0.2f;
    float sustain = 0.7f;
    float release = 0.3f;
};

// Globale AHDSR-Huellkurve (linear, Ausgabe 0..1). Die Legato-Logik (Gate an bei
// der ersten gehaltenen Note, aus nach der letzten) liegt in der Engine.
class Envelope
{
public:
    void prepare(double sampleRate);
    void setParams(const EnvParams& p);

    // gateOn: Idle -> Attack ab 0. Laeuft die Huellkurve (Attack/Hold/Decay/Sustain),
    // passiert nichts (kein Neustart). Waehrend Release (oder Kill) startet der Attack
    // neu ab dem aktuellen Pegel ohne Sprung; die Attack-Dauer wird anteilig zur
    // verbleibenden Strecke (1 - Pegel) skaliert.
    void gateOn();
    // gateOff: startet Release ab dem aktuellen Pegel (in jeder aktiven Phase).
    void gateOff();
    // Schneller Abbau auf 0 in 5 ms (z.B. fuer Voice-Stealing), danach inaktiv.
    void kill();

    float process(); // pro Sample
    bool active() const { return stage_ != Stage::Idle; }

private:
    enum class Stage { Idle, Attack, Hold, Decay, Sustain, Release, Kill };

    void enterAttack(double fraction);
    void enterDecay();
    void enterRelease();
    void startRamp(double target, int samples);
    void stepRamp();
    int toSamples(float seconds) const;

    double sr_ = 48000.0;
    EnvParams p_;
    Stage stage_ = Stage::Idle;
    double level_ = 0.0;
    double target_ = 0.0;
    int remaining_ = 0; // Restsamples der Rampe bzw. des Hold
};

} // namespace dd
