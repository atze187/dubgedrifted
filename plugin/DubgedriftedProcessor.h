#pragma once
#include <limits>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine/Engine.h"
#include "engine/EngineParams.h"
#include "plugin/HostTransport.h"
#include "plugin/ParameterLayout.h"
#include "plugin/PluginState.h"
#include "plugin/ScopeBuffer.h"
#include "plugin/StateHandoff.h"
#include "plugin/UiTrace.h"
#include "plugin/presets/BankFormat.h"

namespace dd {

// Version des gesamten Prozessorzustands (APVTS + PluginState in einem ValueTree).
constexpr int kProcessorStateVersion = 1;

// Instrument: Stereo-Ausgang, MIDI-Eingang (omni).
//
// Threads: Parameter laufen über das APVTS (Atomics). Der PluginState wird auf der Message-Seite
// bearbeitet (setPluginState, setStateInformation; stateLock_ schützt nur diese Seite) und über
// einen lock-freien Dreifachpuffer an den Audio-Thread übergeben. processBlock sperrt nicht und
// allokiert nicht.
//
// processBlock: Parameter und Zustand einmal pro Block lesen, Engine::setParams (jeden Block; die
// Engine wendet nur Änderungen an), Block an den Sample-Positionen der MIDI-Ereignisse teilen, für
// jeden Teilblock die fortgeschriebene Host-Zeit übergeben. MIDI: Note On/Off (Velocity 0 = Off),
// CC (CC 1 Mod Wheel in der Engine, CC 120/123 = alle Noten aus), Pitch Bend, Channel Pressure und
// Poly Aftertouch (beide als globaler Aftertouch). Das Sustain-Pedal (CC 64) hat keine
// Haltefunktion, es geht nur als normaler CC an die Engine (als CC-Slot-Quelle zuweisbar).
//
// Seed: ein geladener Zustand (setStateInformation) startet die Engine neu (Engine::reseed am Anfang
// des nächsten processBlock bzw. im nächsten prepareToPlay): gleiche Seeds und Noten ergeben
// dasselbe Audio, Bypass und Reihenfolge des geladenen Zustands gelten sofort ohne Überblendung.
// Mit randomSeedOnLoad bekommt der Zustand beim Laden eines Presets (loadPreset) einen neuen Seed (Message-Thread);
// ein vom Host wiederhergestellter Zustand behaelt seinen gespeicherten Seed.
//
// Preset-Wechsel (loadPreset): Ausblenden über kPresetFadeSeconds mit eingefrorenen alten Parametern,
// am Nullpunkt neue Parameter + Zustand + Engine::reseed, Einblenden über kPresetFadeSeconds. Die
// Länge in Samples folgt der Samplerate, die Blende läuft über beliebig viele Blöcke und teilt Blöcke
// an beliebiger Stelle. Der Neustart (reseed: O(Puffer), etwa 1 ms bei 192 kHz) liegt bewusst am
// Nullpunkt: er fällt in die schon stille Stelle, der Rest dieses Blocks wird mit der Einblendung neu
// gerendert; ohne Wechsel bleibt processBlock bit-gleich zu vorher (kein Faktor, keine Kopie außer
// den Parametern). Keine Locks, keine Allokation im Audio-Thread.
class DubgedriftedProcessor : public juce::AudioProcessor
{
public:
    static constexpr int kNumMeters = 11; // 4 LFO, 4 Drift, 2 Random, 1 Envelope

    DubgedriftedProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using juce::AudioProcessor::processBlock;
    // Host-Bypass: exakte Stille, die Engine wird nicht gerendert. Der erste umgangene Block ruft
    // Engine::allNotesOff: ein Note-Off während des Bypass erreicht die Engine nicht, ohne das hinge die
    // Note nach dem Bypass (nur Note-Offs weiterzureichen hieße, die Engine weiterlaufen zu lassen, und
    // Noten, die vor dem Bypass begannen, bekämen ihr Off ohnehin nicht zuverlässig). MIDI im Bypass wird
    // sonst verworfen. Effektfahnen und Modulatoren stehen während des Bypass still und laufen danach an
    // derselben Stelle weiter; das Release der freigegebenen Noten klingt nach dem Bypass aus.
    // Zustandsübernahme, Neustart- und Learn-Anfragen bleiben für den nächsten processBlock liegen.
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Dubgedrifted"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // Unendlich (VST3: kInfiniteTail): Freeze hält den Hall beliebig lang, das Delay kann selbst oszillieren.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; } // der Validator lehnt leere Namen ab
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& parameters() { return apvts_; }

    // Aktueller Zustand (inklusive per MIDI-Learn gelernter CCs). Message-Thread.
    PluginState getPluginState();
    // Übernimmt einen bearbeiteten Zustand (gesäubert) und reicht ihn lock-frei an den Audio-Thread.
    // Ein geänderter Seed wirkt ab dem nächsten Block (Engine::reseed). Unveränderte CC-Zuweisungen
    // behalten gelernte Werte. Message-Thread.
    void setPluginState(const PluginState& s);
    // Ändern nur die Effektreihenfolge bzw. den Bypass eines Blocks (ein Lock-Abschnitt, kein Reseed).
    // Ungültige Reihenfolge -> Standard (wie sanitize). Message-Thread.
    void setFxOrder(const FxOrder& order);
    void setFxBypass(FxBlock block, bool bypassed);
    // Ändern genau einen Matrix-Slot 0..31 (gesäubert), den Schalter bzw. den Namen einer Gruppe 0..3
    // (Name gesäubert: leer -> "A".."D"). Je ein Lock-Abschnitt, kein Reseed; ungültige Indizes werden
    // ignoriert. Der Amount der Slots 0..7 gilt nur über die Host-Parameter (siehe PluginState), die
    // UI schreibt ihn dorthin. Message-Thread.
    void setSlot(int slot, const ModSlot& s);
    void setGroupOn(int group, bool on);
    void setGroupName(int group, const juce::String& name);

    // Preset-Wechsel (harter Wechsel mit kurzer Blende, Spec 7.1). Message-Thread. Setzt alle
    // Host-Parameter (applyPresetValues: nicht genannte -> Standard) und den gesäuberten Zustand des
    // Presets (mit randomSeedOnLoad einen neuen, nicht deterministischen Seed) und merkt sich bank/name
    // als aktives Preset mit dem Fingerabdruck des neuen Klangs. Der Audio-Thread blendet über
    // kPresetFadeSeconds aus (mit den Parametern und dem Zustand von vorher), übernimmt am Nullpunkt
    // den neuen Klang (Engine::setParams + Engine::reseed: die Engine startet neu, auch gehaltene Noten
    // enden) und blendet über kPresetFadeSeconds wieder ein. Ein weiteres loadPreset während der Blende:
    // das letzte gewinnt; während des Einblendens wird von der aktuellen Lautstärke aus wieder
    // ausgeblendet (kein Sprung). Ohne laufendes Audio (kein processBlock) gilt der Wechsel mit dem
    // nächsten prepareToPlay sofort.
    static constexpr double kPresetFadeSeconds = 0.05;
    void loadPreset(const Preset& preset, const juce::String& bank);

    // Aktives Preset (bank/name leer = keins) und ob der Klang davon abweicht. Message-Thread.
    struct ActivePreset
    {
        juce::String bank, name;
    };
    ActivePreset activePreset() const;
    // Der aktuelle Klang als Preset (capturePreset: alle Parameter inklusive Slot-Amounts 1..8 und der
    // PluginState) mit diesen Metadaten.
    Preset captureCurrent(const juce::String& name = {}, Category category = Category::Experimental,
                          const juce::StringArray& tags = {}, const juce::String& author = {},
                          const juce::String& description = {});
    // presetFingerprint des aktuellen Klangs (alle Parameter, Seed, Seed-Modus, Reihenfolge, Bypass,
    // 32 Slots, Gruppen, CCs).
    juce::String currentFingerprint();
    // Wahr, wenn der Klang von dem beim Laden/Speichern des aktiven Presets abweicht. Ohne aktives
    // Preset ist der Vergleich der Klang eines frischen Prozessors (Standardparameter, PluginState{}).
    bool hasUnsavedChanges();
    // Nach dem Speichern: bank/name werden aktiv, der aktuelle Klang ist die neue Referenz.
    void setActivePreset(const juce::String& bank, const juce::String& name);

    // Ordner der Nutzerbänke für die Preset-Leiste: BankStore::defaultRoot(); in Testbuilds
    // (DD_TEST_HOOKS) ein Ordner im Temp-Verzeichnis, damit Tests nie die echten Dokumente lesen.
    // Message-Thread.
    juce::File presetRoot() const { return presetRoot_; }
    void setPresetRoot(const juce::File& root) { presetRoot_ = root; }

    // MIDI-Learn für CC-Slot 0..7: wird am Anfang des nächsten processBlock an die Engine gegeben, der
    // nächste eingehende CC (außer CC 0 und 1) wird zugewiesen. Beliebiger Thread.
    void requestLearn(int slot);
    // Bricht ein laufendes oder noch nicht übergebenes Learn ohne Zuweisung ab. Beliebiger Thread.
    void cancelLearn();
    // Der Slot, der gerade auf einen CC wartet (ab requestLearn, bis der CC kam oder abgebrochen wurde),
    // -1 = keiner. Beliebiger Thread.
    int learningSlot() const { return learning_.load(std::memory_order_acquire); }
    // Macht den CC-Slot 0..7 frei (und bricht sein Learn ab); ungültige Indizes werden ignoriert. Message-Thread.
    void clearCcAssignment(int slot);

    // Modulationswerte vom Ende des letzten Blocks. Beliebiger Thread.
    Engine::Meter meterSnapshot() const;

    // Endausgang (nach dem Limiter) für die Performance-Ansicht: processBlock schiebt jeden gerenderten
    // Block hinein (lock-frei, ohne Allokation; im Host-Bypass nichts), die UI liest ihn im Timer.
    ScopeBuffer& scopeBuffer() { return scope_; }

    // Geglättete Last von processBlock in Prozent (0..100) der Echtzeit-Zeit eines Blocks, bezogen auf
    // einen Kern. Beliebiger Thread.
    float cpuLoadPercent() const { return cpuLoad_.load(std::memory_order_relaxed); }

#ifdef DD_TEST_HOOKS
    // Nur für Tests, nur aufrufen, während kein processBlock läuft.
    const Engine& engineForTest() const { return engine_; }
    const PluginState& audioStateForTest() const { return handoff_.readBuffer().state; }
    bool presetFadeActiveForTest() const { return fade_ != Fade::None; }
    // Die zwei Hälften von loadPreset einzeln (Anfrage gesehen, Zustand noch nicht übergeben).
    std::uint32_t beginPresetSwitchForTest() { return beginPresetSwitch(); }
    void finishPresetSwitchForTest(const Preset& p, std::uint32_t serial) { finishPresetSwitch(p, sanitize(p.state), "Test", serial); }
    int presetFadeLengthForTest() const { return fadeLen_; }
#endif

private:
    struct Published
    {
        PluginState state;
        std::uint32_t generation = 0;
        std::uint32_t presetSerial = 0; // letzter vollständig übergebener loadPreset (presetRequest_-Zähler)
    };

    enum class Fade
    {
        None, // volle Lautstärke
        Out,  // blendet mit den eingefrorenen alten Parametern aus
        Hold, // Nullpunkt: Stille, bis der Zustand des angeforderten Presets angekommen ist
        In,   // neuer Klang, blendet ein
    };

    void publishLocked(bool reseed);
    std::uint32_t beginPresetSwitch();
    void finishPresetSwitch(const Preset& preset, PluginState next, const juce::String& bank, std::uint32_t serial);
    void syncLearnedLocked();
    void consumeState();           // Audio-Thread (oder prepareToPlay)
    void buildParams();            // Audio-Thread (oder prepareToPlay)
    void handleMidi(const std::uint8_t* data, int size);
    void renderRange(juce::AudioBuffer<float>& buffer, int start, int length, const HostPosition& host);
    // renderRange mit der Preset-Blende (Audio-Thread).
    void renderFaded(juce::AudioBuffer<float>& buffer, int start, int length, const HostPosition& host);
    void applyFadeRamp(juce::AudioBuffer<float>& buffer, int start, int length, int direction);
    bool switchStateArrived(); // Audio-Thread
    juce::String referenceFingerprintHash(); // Message-Seite, stateLock_ nicht nötig
    void finishLearnIfDone();
    void publishMeter();
    void publishCpuLoad(std::chrono::steady_clock::time_point started, int numSamples);

    juce::AudioProcessorValueTreeState apvts_;
    ParamCache cache_;
    Engine engine_;
    EngineParams params_{};
    double sampleRate_ = 48000.0;

    // Message-Seite
    mutable juce::CriticalSection stateLock_;
    PluginState state_{};
    std::uint32_t generation_ = 0;

    // Übergabe Message -> Audio
    TripleBuffer<Published> handoff_;
    std::atomic<bool> pendingReseed_{false};
    // Preset-Wechsel: loadPreset zählt presetRequest_ hoch, BEVOR es die Parameter setzt; der
    // Audio-Thread friert ab dann seine Parameter ein. presetSerial_ (Message-Seite, unter stateLock_)
    // ist der Zähler des letzten vollständig übergebenen Presets und reist in Published mit.
    std::atomic<std::uint32_t> presetRequest_{0};
    std::uint32_t presetSerial_ = 0;
    ActivePreset active_;
    juce::File presetRoot_;
    juce::String activeRef_; // Hash des Fingerabdrucks beim Laden/Speichern (leer = kein aktives Preset)
    static constexpr int kLearnNone = -1, kLearnCancel = -2; // Werte von learnRequest_ neben 0..7
    std::atomic<int> learnRequest_{kLearnNone};
    std::atomic<int> learning_{-1}; // für die UI, siehe learningSlot()
    // Ergebnis eines MIDI-Learn (Audio -> Message): Bit 63 gültig, Bits 56..62 Generation & 0x7F,
    // Bits 7*s..7*s+6 der CC von Slot s.
    std::atomic<std::uint64_t> learnResult_{0};

    // Audio-Thread
    std::array<int, kNumCcAssignments> ccAudio_{};
    std::uint32_t audioGeneration_ = 0;
    int learnSlot_ = -1;
    bool bypassed_ = false; // letzter Block war ein Host-Bypass
    Fade fade_ = Fade::None;
    int fadeLen_ = 2400;       // Samples pro Blendrichtung (aus der Samplerate)
    int fadePos_ = 2400;       // Verstärkung = fadePos_ / fadeLen_
    std::uint32_t presetSeen_ = 0; // letzter vom Audio-Thread gesehene presetRequest_
    EngineParams heldParams_{};    // Parameter vor buildParams (falls währenddessen ein Wechsel beginnt)
    std::array<float, 256> scratchL_{}, scratchR_{};

    ScopeBuffer scope_;
    std::array<std::atomic<float>, kNumMeters> meter_{};
    std::array<std::atomic<int>, 4> playedNote_{};
    std::array<std::atomic<float>, static_cast<std::size_t>(Target::Count)> targetMod_{};
    std::atomic<float> cpuLoad_{0.0f};
    float cpuSmoothed_ = 0.0f; // Audio-Thread

    // DD_TRACE_UI=1 only (UiTrace.h); declared last so it detaches from the parameters first.
    std::unique_ptr<trace::ParamTrace> paramTrace_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DubgedriftedProcessor)
};

} // namespace dd
