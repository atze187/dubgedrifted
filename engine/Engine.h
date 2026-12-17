#pragma once
#include <array>
#include <cstdint>
#include "engine/Drift.h"
#include "engine/EngineParams.h"
#include "engine/Envelope.h"
#include "engine/Lfo.h"
#include "engine/MidiSources.h"
#include "engine/ModMatrix.h"
#include "engine/Oscillator.h"
#include "engine/RandomSource.h"
#include "engine/VoiceAllocator.h"
#include "engine/fx/FxChain.h"

namespace dd {

// Die Engine verbindet Oszillatoren, Mixer, Modulation und Effektkette (spec 2 bis 5).
//
// Kontrollraster: ein sample-globales Raster von kGrid = 16 Samples (gezählt ab prepare, über alle
// process-Aufrufe hinweg). An jedem Rasterpunkt werden die Quellen gelesen, die Matrix ausgewertet und
// alle Ziele gesetzt (setParams der Effektblöcke, LFO/Drift/Random, Oszillatorparameter). process()
// teilt jeden Block an den Rasterpunkten. Die Oszillatorparameter (Frequenz, Pegel, Pan, Shape,
// Phasenversatz) laufen zwischen zwei Rasterpunkten linear zum neuen Wert (erreicht am letzten Sample
// des Rasterschritts), die Effektblöcke rampen selbst über 16 Samples. Das Ergebnis ist bit-identisch
// für jede Aufteilung in process-Aufrufe, solange Ereignisse (Noten, CCs) an denselben Samples liegen.
//
// Modulator auf Modulator: die am Rasterpunkt k ausgewertete Matrix setzt Rate/Depth/Phase der LFOs und
// Rate/Range der Drifts ab dem Sample nach dem Rasterpunkt; die Quellenwerte, die in die Auswertung bei
// k eingehen, stammen vom Sample des Rasterpunkts selbst. Die Rückwirkung ist damit um höchstens einen
// Rasterschritt verzögert (deterministisch).
//
// Host-Zeit: aus der Host-Zeit am Blockanfang wird pro Sample seconds += 1/sr und
// ppq += bpm/60/sr fortgeschrieben. Die Engine verankert die Zeit an einem Sample und rechnet ab dort
// in ganzen Samples (Anker + k/sr); neu verankert wird nur, wenn die gemeldete Zeit um mehr als ein
// halbes Sample von der Vorhersage abweicht (Sprung), das Tempo oder die Gültigkeit wechselt. Damit
// hängt der Host-Lock der LFOs nicht von der Blockgröße ab. Steht der Transport (Blockanfang gleich
// dem vorigen Blockanfang), wird die Zeit innerhalb des Blocks nicht fortgeschrieben.
//
// Seeds: Drift i bekommt Rng::derive(seed, 100 + i), Random i 200 + i, LFO i 300 + i,
// Oszillator i 400 + i; die FxChain bekommt den Preset-Seed selbst.
// Ein neuer Seed in setParams wirkt erst mit dem nächsten prepare() oder mit reseed().
//
// MIDI-Learn (startCcLearn) und alle MIDI-Methoden gehören auf den Audio-Thread (zwischen den
// process-Aufrufen); der Prozessor muss Anfragen aus der UI dorthin weiterreichen.
//
// Echtzeitfest: process, setParams und die MIDI-Methoden allokieren nicht und sperren nicht.
// prepare allokiert (Puffer der Effekte); reseed bei unveränderter Samplerate nicht.
class Engine
{
public:
    static constexpr int kGrid = 16;

    struct Meter
    {
        float lfo[4];
        float drift[4];
        float random[2];
        float envelope;
        // Gespielte Note je Oszillator (nur Anzeige, 0 = keine; Note 0 wird nicht gemeldet): MIDI = klingende
        // Note (bleibt im Release stehen), Both = gehaltene Note, Auto = keine.
        int playedNote[4];
        // Wert jedes Modulationsziels nach Anwendung der Matrix (natuerliche Einheit, geklemmt auf den
        // Zielbereich, genau der Wert, den die Engine am letzten Rasterpunkt angewendet hat; ohne Routing
        // der Basiswert). Nur Anzeige: wird am Ende jedes Rasterschritts geschrieben, aendert weder DSP
        // noch Zufallsstroeme. Index = static_cast<int>(Target).
        float targetMod[static_cast<int>(Target::Count)];
    };

    void prepare(double sampleRate, int maxBlock);
    void setParams(const EngineParams& p);
    // Setzt den Preset-Seed und stellt den Anfangszustand wie nach prepare() wieder her (alle
    // Zufallsquellen neu geseedet, Fahnen und Noten gelöscht). Allokationsfrei.
    void reseed(std::uint32_t seed);

    void noteOn(int note, float velocity);
    void noteOff(int note, float releaseVelocity);
    void allNotesOff();
    void controlChange(int cc, float v); // v 0..1
    void pitchBend(float v);             // -1..1; +-2 Halbtoene fest auf MIDI/BOTH-Oszillatoren, plus Quelle
    void aftertouch(float v);            // 0..1

    void startCcLearn(int slot);
    void cancelCcLearn();
    bool isCcLearning(int slot) const;
    int ccAssignment(int slot) const; // aktuelle Zuweisung (auch nach Learn), 0 = frei

    // Schreibt n Samples nach l und r (der Inhalt wird überschrieben).
    void process(float* l, float* r, int n, const HostTime& host);

    const Meter& meter() const { return meter_; }
    std::uint32_t seed() const { return seed_; }

    // Wert eines Ziels nach Anwendung der Modulation mod (Summe der Matrix-Beiträge) auf base,
    // in der natürlichen Einheit des Ziels und geklemmt auf den Parameterbereich (siehe Engine.cpp).
    // Oktav-Ziele: base * 2^(mod * targetRange), Einheits-Ziele (Halbtöne, Cent, Bit, Samples, dB):
    // base + mod * targetRange, sonst base + mod. Nicht endliches mod wird ignoriert.
    static float modulatedValue(Target t, float base, float mod);

    // Letzte Sicherung: nicht endliche Samples werden zu 0.
    static void sanitizeOutput(float* l, float* r, int n);

private:
    struct Voice
    {
        float gain = 0.0f;   // Voice-Gain eines MIDI-Oszillators
        float target = 0.0f;
        int note = -1;       // klingende Note (bleibt im Release stehen)
        int pending = -1;    // neue Note nach dem Ducking (Stehlen)
        bool switching = false;
    };

    struct OscState
    {
        // Werte am letzten und am neuen Rasterpunkt; pro Sample linear interpoliert.
        // Pan wird als Equal-Power-Gains (wie mixChannels) interpoliert: gl = level * cos, gr = level * sin.
        float freq0 = 0.0f, freq1 = 0.0f;
        float gl0 = 0.0f, gl1 = 0.0f;
        float gr0 = 0.0f, gr1 = 0.0f;
        float shape0 = 0.0f, shape1 = 0.0f;
        float width0 = 0.0f, width1 = 0.0f;
    };

    void prepareState();
    void applyStaticParams();
    void pushModulatorParams();
    void controlUpdate();
    void updateOscTargets();
    void setTargetMeter(Target t, float v);
    void publishOscTargets(int i);
    void updateEffects();
    void advanceModulators(const HostTime& ht);
    void renderSample(float& outL, float& outR);
    float oscFreq(int i) const; // Hz inkl. Modulation (letzter Rasterpunkt)
    void snapOscFreq(int i);
    void assignNote(int osc, int note);
    HostTime hostTimeNow() const;
    void beginBlockHostTime(const HostTime& host);
    double hostBpm() const;
    float mod(Target t) const { return mod_[static_cast<std::size_t>(t)]; }

    double sr_ = 48000.0;
    int maxBlock_ = 0;
    bool prepared_ = false;
    std::uint32_t seed_ = 1;
    EngineParams params_{};
    EngineParams applied_{}; // zuletzt angewandte statische Werte (Änderungserkennung)
    bool appliedValid_ = false;

    std::array<Oscillator, 4> osc_{};
    std::array<OscState, 4> oscState_{};
    std::array<Voice, 4> voice_{};
    VoiceAllocator alloc_;
    std::array<bool, 128> keyHeld_{};
    int keysHeld_ = 0;
    Envelope env_;
    EnvParams envSan_{};
    float sustainSmoothed_ = 0.7f;
    float sustainCoeff_ = 0.0f;
    float voiceStep_ = 1.0f / 240.0f;

    std::array<Lfo, 4> lfo_{};
    std::array<Drift, 4> drift_{};
    std::array<RandomSource, 2> random_{};
    MidiSources midi_;
    ModMatrix matrix_;
    std::array<float, 4> lfoVal_{};
    std::array<float, 4> driftVal_{};
    std::array<float, 2> randomVal_{};
    float envVal_ = 0.0f;

    SourceValues sources_{};
    TargetValues mod_{};

    FxChain fx_;
    // zuletzt gesendete Effektparameter: setParams nur bei Änderung (spart Rampen/Koeffizienten)
    std::array<float, 5> sentFilter_{};
    std::array<float, 7> sentTexture_{};
    std::array<float, 5> sentDelay_{};
    std::array<float, 4> sentReverb_{};
    std::array<float, 6> sentShimmer_{};
    std::array<float, 3> sentOutput_{};
    bool sentValid_ = false;

    int gridPos_ = 0; // 0 = nächstes Sample ist ein Rasterpunkt
    bool firstGrid_ = true;

    // Host-Zeit
    bool anchorValid_ = false;
    HostTime anchor_{};
    std::int64_t anchorSample_ = 0;
    std::int64_t sampleCounter_ = 0;
    bool haveLastBlock_ = false;
    HostTime lastBlock_{};
    bool stopped_ = false;
    HostTime blockHost_{};
    double ppqPerSample_ = 0.0;

    Meter meter_{};
};

} // namespace dd
