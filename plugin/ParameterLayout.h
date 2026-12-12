#pragma once
#include <atomic>
#include <functional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine/EngineParams.h"
#include "plugin/PluginState.h"

namespace dd {

// Versionshinweis aller Parameter-IDs (juce::ParameterID). Neue Parameter späterer Versionen
// bekommen einen höheren Hinweis, bestehende behalten 1.
constexpr int kParameterVersion = 1;
constexpr int kNumAutomatableSlots = 8; // Tab A (spec 7.1)

// Host-Parameter (automatisierbar), IDs stabil, Schema dd.<gruppe>.<name>. Reihenfolge = Reihenfolge
// im Host. Die Liste ist in tests/plugin/test_ParameterLayout.cpp festgeschrieben; jede Änderung
// bricht den Test (bestehende IDs nie umbenennen, nur neue anhängen).
//
//   dd.oscN.wave        Choice Sine/Triangle/Saw/Square/Noise        (N = 1..4)
//   dd.oscN.shape       -1..1
//   dd.oscN.mode        Choice Auto/MIDI/Both
//   dd.oscN.semitones   -48..48 st (Schritt 1)
//   dd.oscN.cents       -100..100 ct
//   dd.oscN.level       0..1
//   dd.oscN.pan         -1..1
//   dd.oscN.mute        Bool
//   dd.oscN.width       0..1 (Stereo Width = Phasenversatz bis 120 Grad)
//   dd.global.root      0..127 (MIDI-Note, 48 = C3)
//   dd.env.attack, dd.env.hold, dd.env.decay, dd.env.release   s
//   dd.env.sustain      0..1
//   dd.lfoN.shape       Choice Sine/Triangle/Saw Up/Saw Down/Square/Random/Sample & Hold  (N = 1..4)
//   dd.lfoN.rate        0,001..50 Hz
//   dd.lfoN.sync        Bool
//   dd.lfoN.division    Choice der 36 Sync-Stufen (1/32 .. 64 Bars T)
//   dd.lfoN.depth, dd.lfoN.phase                              0..1
//   dd.lfoN.retrigger, dd.lfoN.hostLock                       Bool
//   dd.lfoN.rateDrift, dd.lfoN.depthDrift, dd.lfoN.shapeDrift 0..1
//   dd.driftN.rate      0,0005..20 Hz                             (N = 1..4)
//   dd.driftN.range, dd.driftN.smoothing                      0..1
//   dd.randomN.mode     Choice Sample & Hold/Slew                 (N = 1..2)
//   dd.randomN.rate     0,01..200 Hz
//   dd.randomN.sync     Bool
//   dd.randomN.division Choice der 36 Sync-Stufen
//   dd.randomN.slewTime 0,001..10 s
//   dd.randomN.noteTrigger Bool
//   dd.filter.cutoff (Hz), dd.filter.resonance, dd.filter.type, dd.filter.drive, dd.filter.mix
//   dd.texture.saturation, dd.texture.resonatorFreq (Hz), dd.texture.resonatorFeedback,
//   dd.texture.bitDepth, dd.texture.crushRate, dd.texture.crushMix, dd.texture.mix
//   dd.delay.time (s), dd.delay.sync, dd.delay.division, dd.delay.feedback, dd.delay.tone,
//   dd.delay.wow, dd.delay.mix
//   dd.reverb.size, dd.reverb.decay (s), dd.reverb.damping, dd.reverb.mix, dd.reverb.freeze
//   dd.shimmer.amount, dd.shimmer.mix, dd.shimmer.feedback, dd.shimmer.pitch (st),
//   dd.shimmer.diffusion, dd.shimmer.tone (Hz)
//   dd.output.pan, dd.output.width, dd.output.volume (dB)
//   dd.mod.slotN.amount -1..1                                     (N = 1..8, nur Tab A)
//
// VERTRAG des gespeicherten Zustands: Choice-Parameter speichern den Index ihrer Liste (Host-Zustand,
// Presets, Host-Automation normalisiert ueber die Listenlaenge). Alle Choice-Listen (wave, mode,
// lfo shape, random mode und die 36 Sync-Stufen in lfo/random/delay division) sind APPEND-ONLY: nie
// einfuegen, umordnen oder umbenennen. Festgeschrieben in tests/plugin/test_ModContract.cpp.
//
// Keine Parameter (liegen im PluginState): Inhalt der Matrix-Slots (Quelle, Ziel, Polarität,
// Amount-Mod aller Slots und die Amounts der Slots 9..32), Gruppenschalter und -namen,
// Effektreihenfolge, Bypass, Seed und Seed-Modus, CC-Zuweisungen.

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// Alle Parameter-IDs in Layout-Reihenfolge.
const std::vector<juce::String>& parameterIds();

// ID des Amounts von Slot 0..7 ("dd.mod.slot1.amount" ..).
juce::String slotAmountId(int slot);

// Hält die rohen Parameterzeiger für den Audio-Thread. Konstruktion auf dem Message-Thread;
// read() ist allokationsfrei und sperrt nicht.
class ParamCache
{
public:
    explicit ParamCache(const juce::AudioProcessorValueTreeState& apvts);
    // Schreibt alle Parameterwerte nach p (inklusive der Amounts der Slots 1..8).
    void read(EngineParams& p) const;

private:
    struct Entry
    {
        const std::atomic<float>* value;
        const std::function<void(EngineParams&, float)>* apply;
    };
    std::vector<Entry> entries_;
};

// Engine-Parameter aus APVTS und PluginState: Slot-Amounts 1..8 aus den Parametern, Slots 9..32
// und alle übrigen Slot-Felder aus dem Zustand. Message-Thread (oder Tests).
EngineParams buildEngineParams(const juce::AudioProcessorValueTreeState& apvts, const PluginState& state);

} // namespace dd
