#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <juce_data_structures/juce_data_structures.h>
#include "engine/EngineParams.h"
#include "engine/ModMatrix.h"
#include "engine/fx/FxChain.h"

namespace dd {

// Version des PluginState-Baums. Neuere Versionen werden tolerant gelesen (unbekannte Schlüssel
// ignoriert, fehlende Schlüssel = Standardwerte).
constexpr int kPluginStateVersion = 1;
constexpr int kMaxGroupNameLength = 24;
constexpr int kNumCcAssignments = 8;

// Alles am Klang, was kein Host-Parameter ist (die Parameterwerte liegen im APVTS):
// Seed, Seed-Modus, Effektreihenfolge, Bypass, die 32 Matrix-Slots, Gruppenschalter und -namen und
// die CC-Zuweisungen. Von den Slots 1..8 gilt der Amount aus den Host-Parametern
// (dd.mod.slotN.amount); slots[0..7].amount wird hier mitgeführt, aber von buildEngineParams nicht
// benutzt. Quelle, Ziel, Polarität und Amount-Mod aller 32 Slots liegen hier.
struct PluginState
{
    std::uint32_t seed = 1;
    bool randomSeedOnLoad = false;
    FxOrder order = defaultFxOrder();
    std::array<bool, 4> bypass{}; // Index = FxBlock
    std::array<ModSlot, kNumSlots> slots{};
    std::array<bool, 4> groupOn{true, true, true, true};
    std::array<juce::String, 4> groupNames{"A", "B", "C", "D"};
    std::array<int, kNumCcAssignments> ccAssignments{}; // CC-Nummer pro CC-Slot, 0 = frei

    bool operator==(const PluginState& other) const;
};

// Standardname der Gruppe 0..3 ("A".."D").
juce::String defaultGroupName(int group);

// Säubert einen Zustand wie beim Laden: Amounts nicht endlich -> 0, sonst auf -1..1 geklemmt;
// Quellen/Ziele außerhalb des Enum-Bereichs -> None/Count; ungültige Reihenfolge -> Standard;
// Gruppennamen ohne Steuerzeichen, getrimmt, auf kMaxGroupNameLength gekürzt, leer -> "A".."D";
// CC-Zuweisungen 0 oder 2..127 (1 ist das Mod Wheel), sonst 0; ein doppelter CC bleibt nur im
// ersten Slot.
PluginState sanitize(PluginState s);

juce::ValueTree toTree(const PluginState& s);
// nullopt nur, wenn die Wurzel unbrauchbar ist (ungültig oder falscher Typ). Sonst ist das Ergebnis
// gesäubert (siehe sanitize); fehlende oder unlesbare Werte ergeben Standardwerte, unbekannte
// Schlüssel und Kinder werden ignoriert. Wirft nie.
std::optional<PluginState> fromTree(const juce::ValueTree& tree);

// Überträgt den Zustand in die Engine-Parameter (Reihenfolge, Bypass, alle 32 Slots, Gruppen,
// CC-Zuweisungen, Seed). Die Amounts der Slots 1..8 setzt danach ParamCache::read.
void applyPluginState(const PluginState& s, EngineParams& p);

} // namespace dd
