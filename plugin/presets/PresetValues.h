#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/PluginState.h"
#include "plugin/presets/BankFormat.h"

namespace dd {

// Hält den aktuellen Klang als Preset fest: ALLE Host-Parameter (in Layout-Reihenfolge, Zahl als
// double, Bool-Parameter als bool, Auswahl als Index; inklusive dd.mod.slotN.amount) plus den
// PluginState. Weil die Amounts der Slots 1..8 automatisierbare Parameter sind und
// state.slots[0..7].amount nicht maßgeblich ist, werden diese vier Felder im Ergebnis auf die
// Parameterwerte gesetzt (der gespeicherte Zustand ist damit in sich stimmig). Das Ergebnis ist
// gesäubert (sanitizePreset). Message-Thread.
Preset capturePreset(const juce::AudioProcessorValueTreeState& apvts, const PluginState& state,
                     const juce::String& name, Category category, const juce::StringArray& tags,
                     const juce::String& author, const juce::String& description);

// Setzt ALLE Parameter des Layouts über die normale Parameter-API (je Parameter beginChangeGesture,
// setValueNotifyingHost, endChangeGesture; so sieht der Host jede Änderung): den Wert aus
// preset.parameters (außerhalb des Bereichs geklemmt) oder, wenn das Preset den Parameter nicht
// nennt oder der Eintrag ungültig ist (NaN, unendlich, weder Zahl noch bool), den Standardwert.
// Ein Preset ist ein vollständiger Schnappschuss: nach dem Anwenden hängt der Klang nur vom Preset
// ab, nicht vom vorher geladenen. Unbekannte IDs im Preset werden ignoriert.
// Den PluginState setzt der Aufrufer danach mit DubgedriftedProcessor::setPluginState (der
// atomare Wechsel mit Überblendung kommt in Task 23). Message-Thread.
void applyPresetValues(juce::AudioProcessorValueTreeState& apvts, const Preset& preset);

} // namespace dd
