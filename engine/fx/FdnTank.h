#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "engine/fx/PrimeTable.h"

namespace dd {

// Gemeinsamer Kern von FdnReverb und ShimmerReverb: 8-Linien-Feedback-Delay-Netzwerk.
// - Eingang: je Kanal zwei Schroeder-Allpässe (Diffusion), L speist die geraden, R die ungeraden Linien.
// - Linien: teilerfremde Längen (Primzahlen) aus festen Basislängen, skaliert über size; Längenänderungen
//   gleiten (0,1 s), jede Linie wird minimal über einen festen, aus dem Seed abgeleiteten Sinus
//   moduliert (0,25 ms Tiefe) und mit einem Allpass erster Ordnung fraktional gelesen (verlustfrei,
//   wichtig für Freeze).
// - Pro Linie Dämpfungs-Tiefpass (Einpol, DC-Verstärkung 1) und Gain g_i = exp(decayK * L_i),
//   danach Hadamard-Matrix (orthogonal, 1/sqrt(8)).
// - Freeze blendet über 50 ms Gain und Dämpfung auf verlustfrei (g = 1, Tiefpass flach) und den
//   Eingang auf 0. Ein flacher Tiefpass ist die exakte Kompensation seines Verlusts: mit Dämpfung
//   ließe sich der Pegel nicht halten. Die Klangfarbe der Fahne bleibt die beim Einfrieren.
// - Ausgang: unnormierte Stereo-Abgriffe (zwei orthogonale Hadamard-Zeilen) der Linienausgänge.
class FdnTank
{
public:
    static constexpr int kLines = 8;

    void prepare(double sampleRate, std::uint32_t seed, std::uint32_t stream);
    void reset();
    // size01 0..1; der erste Aufruf nach prepare/reset springt, danach gleiten die Längen.
    void setSize(float size01);
    void setFreeze(bool on) { freezeTarget_ = on ? 1.0f : 0.0f; }
    // Mittlere Ziel-Linienlänge in Samples.
    float meanTargetLength() const { return meanTarget_; }

    // decayK = ln(Gain pro Sample) <= 0. dampA: Einpol-Koeffizient der Dämpfung (1 = aus).
    // diffusion: Allpass-Gain der Eingangsdiffusion 0..0,75.
    void process(float inL, float inR, float decayK, float dampA, float diffusion, float& outL, float& outR);

    // Wet-Gain, der weißes Rauschen im eingeschwungenen Zustand auf etwa Eingangs-RMS bringt.
    static float normGain(float meanLength, float decayK, float dampA);
    // Einpol-Koeffizient für eine Grenzfrequenz.
    static float onePoleA(float hz, double sampleRate);

private:
    struct Diffuser
    {
        std::vector<float> buf;
        std::size_t pos = 0;
    };

    float diffuse(Diffuser& d, float x, float g);

    double sampleRate_ = 48000.0;
    PrimeTable primes_;
    std::array<std::vector<float>, kLines> lines_;
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
    std::array<Diffuser, 4> diff_;

    std::array<float, kLines> target_ {};
    std::array<float, kLines> cur_ {};
    float meanTarget_ = 1000.0f;
    float lastSize_ = -1.0f;
    bool snapped_ = false;
    float glideCoeff_ = 0.0f;
    float modDepth_ = 0.0f;

    std::array<float, kLines> apY_ {};
    std::array<float, kLines> lp_ {};
    std::array<float, kLines> lfoK_ {};
    std::array<float, kLines> lfoS_ {}, lfoC_ {};
    std::array<float, kLines> lfoS0_ {}, lfoC0_ {};

    float freezeAmt_ = 0.0f;
    float freezeTarget_ = 0.0f;
    float freezeStep_ = 0.0f;

    // Cache g_i = exp(decayK * L_i): nur neu berechnet, wenn decayK oder die (gleitende) Laenge sich
    // aendert. Im eingeschwungenen Zustand ohne Decay-/Size-Rampe entfallen damit alle exp-Aufrufe.
    float gainK_ = 1.0f; // decayK <= 0, daher nie ein gueltiger Schluessel
    std::array<float, kLines> gainLen_ {};
    std::array<float, kLines> gain_ {};
};

} // namespace dd
