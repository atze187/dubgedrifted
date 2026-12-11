#pragma once
#include <vector>
#include <juce_core/juce_core.h>
#include "plugin/presets/BankFormat.h"

namespace dd::factory {

// Die 24 Werkspresets von Dubgedrifted, in Code definiert. Jedes Preset wird über die echte
// Parameterschicht gebaut (createLayout/APVTS im DubgedriftedProcessor plus PluginState) und mit
// capturePreset festgehalten, ungültige IDs oder Bereiche können so nicht entstehen. Das Werkzeug
// dd_make_factory_bank schreibt daraus plugin/presets/factory/Factory.bank.json; die Tests
// vergleichen die eingebettete Datei mit dieser Definition.
//
// Braucht eine JUCE-Umgebung (juce::ScopedJuceInitialiser_GUI), weil der Prozessor erzeugt wird.
Bank buildFactoryBank();

// Festes Renderformat für Messung und Tests: 48 kHz, Blöcke zu 256 Samples, Host spielt bei 120 bpm.
constexpr double kRenderSampleRate = 48000.0;
constexpr int kRenderBlock = 256;
constexpr double kRenderBpm = 120.0;

struct Render
{
    std::vector<float> left, right;
};

// Lädt das Preset wie das Plugin (applyPresetValues, setPluginState, prepareToPlay) und rendert
// `seconds` Sekunden durch einen echten DubgedriftedProcessor. withNote: zusätzlich ein Note-On
// (C3 = 60, Velocity 0,8) am Anfang und ein Note-Off nach zwei Dritteln, sonst kein MIDI.
Render renderPreset(const Preset& preset, double seconds, bool withNote = false);

struct Stats
{
    bool finite = true;
    double rmsDb = -200.0;           // über beide Kanäle
    double peakDb = -200.0;          // größter Betrag beider Kanäle
    double fractionAboveMinus1 = 0.0; // Anteil der Frames mit Betrag über -1 dBFS (Limiter-Nähe)
};

Stats analyse(const Render& r);

} // namespace dd::factory
