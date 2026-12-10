#include "engine/Lfo.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
constexpr double kTwoPiD = 6.283185307179586476925;
constexpr double kPiD = 3.141592653589793238463;

// Host Lock: der Abstand zur Transportphase klingt mit dieser Zeitkonstante ab.
// Nach 5 Zeitkonstanten (300 ms) sind weniger als 1 % des Sprungs uebrig.
constexpr double kGlideTau = 0.06;

// Relative Randomness (spec 4.3). Startwerte, am Gehoer nachzujustieren.
constexpr double kDriftRatio = 0.25;   // Grenzfrequenz der Drift-Kanaele relativ zur LFO-Rate
constexpr double kDriftShaping = 2.0;  // tanh-Steilheit: Random Walk (Std 0,5) -> -1..+1 ohne harte Kante
constexpr float kMaxMorph = 0.5f;      // Sine/Triangle/Square: hoechstens halb zur Nachbarform ueberblenden
constexpr float kMaxSkew = 0.2f;       // Saws: Spitze wandert hoechstens 20 % der Periode Richtung Nachbar-Saw
constexpr double kDefaultBpm = 120.0;  // Tempo, solange der Host keins liefert
constexpr double kMinBpm = 1.0;
constexpr double kMaxBpm = 1000.0;

double frac(double x) { return x - std::floor(x); }

// auf -0,5..+0,5 (kuerzester Weg auf dem Phasenkreis)
double wrapHalf(double x) { return x - std::floor(x + 0.5); }

// Drei gleiche Einpol-Tiefpaesse hintereinander (aus dubgefahren TapeDelay): das Zufallssignal
// faellt oberhalb der Grenzfrequenz mit 18 dB/Okt. ab, der Verlauf ist glatt und sprungfrei.
// In double, weil bei 0,001 Hz LFO-Rate der Koeffizient bei etwa 1e-8 liegt.
double cascade3(std::array<double, 3>& st, double coeff, double x)
{
    st[0] += coeff * (x - st[0]);
    st[1] += coeff * (st[0] - st[1]);
    st[2] += coeff * (st[1] - st[2]);
    return st[2];
}

// Verstaerkung, die gleichverteiltes Rauschen (Std 0,577) nach cascade3 auf Std 0,5 bringt.
// Varianz der Kaskade: a^6 * (1 + 4q + q^2) / (1 - q)^5 mit q = (1 - a)^2.
double randomWalkGain(double a)
{
    const double q = (1.0 - a) * (1.0 - a);
    const double oneMinusQ = a * (2.0 - a);
    const double variance = std::pow(a, 6.0) * (1.0 + 4.0 * q + q * q) / std::pow(oneMinusQ, 5.0);
    return 0.5 / (0.5774 * std::sqrt(variance));
}

// Phasengleich zum Sinus: 0 -> +1 -> -1 -> 0.
double triangle(double q) { return q < 0.25 ? 4.0 * q : (q < 0.75 ? 2.0 - 4.0 * q : 4.0 * q - 4.0); }

// Steigt von -1 auf +1 bis zur Spitze, faellt danach auf -1. peak 1 = SawUp, 0 = SawDown.
double skewedSaw(double q, double peak)
{
    if (q < peak)
        return -1.0 + 2.0 * q / peak;
    return 1.0 - 2.0 * (q - peak) / (1.0 - peak);
}
} // namespace

void Lfo::prepare(double sampleRate, std::uint32_t seed)
{
    sr_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    // Eigener Strom pro Drift-Kanal und fuer die Zufallswerte, alle aus dem Seed.
    for (std::size_t ch = 0; ch < driftRng_.size(); ++ch)
        driftRng_[ch] = Rng(Rng::derive(seed, static_cast<std::uint32_t>(ch + 1)));
    valueRng_ = Rng(Rng::derive(seed, 4));
    for (auto& w : walk_)
        w = {0.0, 0.0, 0.0};
    driftRateHz_ = -1.0; // erzwingt Neuberechnung
    glideDecay_ = std::exp(-1.0 / (kGlideTau * sr_));

    phase_ = 0.0;
    lastPhase_ = 0.0;
    lockOffset_ = 0.0;
    bpm_ = kDefaultBpm;
    fresh_ = true;
    lockedLast_ = false;
    freeLockLast_ = false;
    freeTarget_ = 0.0;
    lastSeconds_ = 0.0;
    lastRateHz_ = 0.0f;
    lastDepth_ = 0.0f;
    prevValue_ = valueRng_.nextBipolar();
    curValue_ = valueRng_.nextBipolar();
    prevOutPhase_ = 0.0;
}

void Lfo::setParams(const LfoParams& p) { p_ = p; }

void Lfo::retrigger()
{
    if (!p_.retrigger || lockedLast_)
        return;
    phase_ = 0.0;
    fresh_ = true; // keine Zyklus-Erkennung fuer den Sprung selbst
    drawNextRandom();
}

void Lfo::updateDriftFilter(double baseRateHz)
{
    if (baseRateHz == driftRateHz_)
        return;
    driftRateHz_ = baseRateHz;
    const double fc = kDriftRatio * baseRateHz;
    driftCoeff_ = std::min(1.0, 1.0 - std::exp(-kTwoPiD * fc / sr_));
    driftGain_ = randomWalkGain(driftCoeff_);
}

double Lfo::nextDrift(int channel)
{
    const auto ch = static_cast<std::size_t>(channel);
    // Verstaerkung auf das Eingangsrauschen: bei Ratenwechsel springt der Ausgang nicht.
    const double x = static_cast<double>(driftRng_[ch].nextBipolar()) * driftGain_;
    return std::tanh(kDriftShaping * cascade3(walk_[ch], driftCoeff_, x));
}

void Lfo::drawNextRandom()
{
    prevValue_ = curValue_;
    curValue_ = valueRng_.nextBipolar();
}

float Lfo::shapeValue(double q, float morph)
{
    const double m = morph;
    switch (p_.shape)
    {
    case LfoShape::Sine:
    {
        const double s = std::sin(kTwoPiD * q);
        return static_cast<float>(s + kMaxMorph * m * (triangle(q) - s));
    }
    case LfoShape::Triangle:
    {
        const double t = triangle(q);
        return static_cast<float>(t + kMaxMorph * m * (std::sin(kTwoPiD * q) - t));
    }
    case LfoShape::SawUp: return static_cast<float>(skewedSaw(q, 1.0 - kMaxSkew * m));
    case LfoShape::SawDown: return static_cast<float>(skewedSaw(q, kMaxSkew * m));
    case LfoShape::Square:
    {
        const double sq = q < 0.5 ? 1.0 : -1.0;
        return static_cast<float>(sq + kMaxMorph * m * (triangle(q) - sq));
    }
    case LfoShape::Random:
    {
        // Kosinus-Uebergang vom vorigen zum aktuellen Zielwert, stetig ueber die Zyklusgrenze.
        const double k = 0.5 - 0.5 * std::cos(kPiD * q);
        return static_cast<float>(prevValue_ + (curValue_ - prevValue_) * k);
    }
    case LfoShape::SampleHold: return curValue_;
    }
    return 0.0f;
}

float Lfo::process(const HostTime& host)
{
    const bool timeOk = host.valid && std::isfinite(host.ppqPosition) && std::isfinite(host.seconds);
    const bool bpmOk = host.valid && std::isfinite(host.bpm) && host.bpm > 0.0;
    if (bpmOk)
        bpm_ = std::clamp(host.bpm, kMinBpm, kMaxBpm);

    const double freeRate = std::clamp(static_cast<double>(p_.rateHz), static_cast<double>(kMinRateHz),
                                       static_cast<double>(kMaxRateHz));
    const double quarters = syncQuarterNotes(p_.division);
    const double baseRate = p_.tempoSync ? (bpm_ / 60.0) / quarters : freeRate;

    // Drift-Kanaele laufen immer (auch bei 0 %), damit der Zufallsstrom unabhaengig von den Reglern ist.
    updateDriftFilter(baseRate);
    const double dRate = nextDrift(0);
    const double dDepth = nextDrift(1);
    const double dShape = nextDrift(2);

    const bool locked = p_.hostLock && timeOk && (!p_.tempoSync || bpmOk);
    double inc = 0.0;
    if (locked)
    {
        double target = 0.0;
        if (p_.tempoSync)
        {
            target = frac(host.ppqPosition / quarters);
        }
        else
        {
            // Freie Rate: Ziel = Integral der Rate ueber die Transportzeit, nicht seconds * rate
            // (sonst wuerde jede Ratenaenderung, z.B. per Matrix, das Ziel um seconds * delta verschieben).
            // Verankert absolut beim Einrasten; ein Transportsprung verschiebt das Ziel um dt * rate,
            // ein Stopp (dt = 0) haelt es an. Der Sprung selbst wird unten weich nachgeglitten.
            if (fresh_ || !freeLockLast_)
                freeTarget_ = frac(host.seconds * freeRate);
            else
                freeTarget_ = frac(freeTarget_ + (host.seconds - lastSeconds_) * freeRate);
            lastSeconds_ = host.seconds;
            target = freeTarget_;
        }
        // phase_ ist die Vorhersage aus dem letzten Sample. Weicht das Ziel ab (Transportsprung,
        // Wechsel aus dem Freilauf), wird der Abstand nicht uebernommen, sondern klingt ab.
        lockOffset_ = fresh_ ? 0.0 : wrapHalf(phase_ - target) * glideDecay_;
        if (std::abs(lockOffset_) < 1e-12)
            lockOffset_ = 0.0;
        phase_ = frac(target + lockOffset_);
        inc = baseRate / sr_; // Rate Drift ruht, der Transport bestimmt die Phase
        lastRateHz_ = static_cast<float>(baseRate);
    }
    else
    {
        const double rate = baseRate * std::exp2(static_cast<double>(p_.rateDrift) * dRate);
        inc = rate / sr_;
        lastRateHz_ = static_cast<float>(rate);
    }
    lockedLast_ = locked;
    freeLockLast_ = locked && !p_.tempoSync;

    lastPhase_ = phase_;
    const double outPhase = frac(phase_ + static_cast<double>(p_.phase));
    // Zyklusgrenze (vor- oder rueckwaerts) -> neuer Zufallswert
    if (!fresh_ && std::abs(outPhase - prevOutPhase_) > 0.5)
        drawNextRandom();
    prevOutPhase_ = outPhase;
    fresh_ = false;

    const float morph = p_.shapeDrift * static_cast<float>(0.5 + 0.5 * dShape);
    const float depth = p_.depth * (1.0f - 0.5f * p_.depthDrift * static_cast<float>(0.5 + 0.5 * dDepth));
    lastDepth_ = depth;
    const float out = depth * shapeValue(outPhase, morph);

    phase_ = frac(phase_ + inc);
    return out;
}

} // namespace dd
