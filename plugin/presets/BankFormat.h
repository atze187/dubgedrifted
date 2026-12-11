#pragma once
#include <optional>
#include <vector>
#include <juce_core/juce_core.h>
#include "plugin/PluginState.h"

namespace dd {

// Version der bank.json. Neuere Dateien werden abgelehnt und nie überschrieben; ältere Versionen
// werden gelesen und mit Standardwerten ergänzt (heute gibt es nur Version 1).
constexpr int kBankVersion = 1;
constexpr int kMaxPresetNameLength = 32;
constexpr int kMaxBankNameLength = 64;
constexpr int kMaxPresetsPerBank = 1024;
// Name der mitgelieferten Werksbank. Reserviert: eine Nutzerbank darf nicht so heißen (bankNameProblem).
constexpr const char* kFactoryBankName = "Factory";
constexpr int kMaxJsonDepth = 64; // tiefere Verschachtelung von [ und { gilt als beschädigt (Parser rekursiv)

constexpr int kMaxTagsPerPreset = 16;
constexpr int kMaxTagLength = 24;
constexpr int kMaxAuthorLength = 64;
constexpr int kMaxDescriptionLength = 1024;
constexpr int kMaxParameterEntries = 1024;      // Einträge in "parameters"
constexpr int kMaxParameterIdLength = 64;
constexpr double kMaxParameterMagnitude = 1.0e6; // Zahlen in "parameters" werden vor dem Lesen darauf geklemmt
constexpr int kNksPageSize = 8;
constexpr int kMaxNksPages = 32;

// Kategorien (fest, Spec 7.2). Die JSON-Texte sind stabil und dürfen nie umbenannt werden.
enum class Category
{
    Atmospheres,
    Drones,
    DubAtmospheres,
    ShimmerSpaces,
    RhythmicMotion,
    Experimental,
};
constexpr int kNumCategories = 6;

// Stabiler JSON-Text: "atmospheres", "drones", "dub-atmospheres", "shimmer-spaces",
// "rhythmic-motion", "experimental".
const char* categoryId(Category c);
// Anzeigename: "Atmospheres", "Drones", "Dub Atmospheres", ...
juce::String categoryName(Category c);
// Unbekannter oder leerer Text (Groß-/Kleinschreibung egal) -> Experimental.
Category categoryFromId(const juce::String& id);

// Ein Preset. Metadaten (name, category, tags, author, description, nksPages) und der Klang:
// - parameters: Objekt Parameter-ID -> Zahl (double) oder bool. ALLE Host-Parameter stehen hier,
//   auch dd.mod.slotN.amount (N = 1..8): state.slots[0..7].amount wird mitgeführt, ist aber nicht
//   maßgeblich (Task 16). Behandle das var als unveränderlich (Kopien teilen das Objekt): zum
//   Ändern parametersWith() benutzen.
// - state: der PluginState (Seed, Seed-Modus, Reihenfolge, Bypass, 32 Slots, Gruppen, CCs).
// - nksPages: Parameter-IDs in 8er-Seiten für NKS; wird gespeichert, noch nicht benutzt.
struct Preset
{
    juce::String name;
    Category category = Category::Experimental;
    juce::StringArray tags;
    juce::String author, description;
    PluginState state;
    juce::var parameters; // void oder Objekt
    std::vector<std::vector<juce::String>> nksPages;
};

struct Bank
{
    int version = kBankVersion;
    std::vector<Preset> presets;
    bool readOnly = false; // Werksbank oder bank.json mit "readOnly": true: Speichern und Löschen abgelehnt
};

// Leer = der Name ist in Ordnung, sonst eine englische Meldung. Probleme: nach dem Säubern leer,
// länger als kMaxPresetNameLength, schon in der Bank (ohne Beachtung der Groß-/Kleinschreibung).
juce::String presetNameProblem(const juce::String& name, const Bank& bank);

// Leer = in Ordnung, sonst eine englische Meldung. Probleme: leer, länger als kMaxBankNameLength,
// Zeichen, die in Dateinamen nicht erlaubt sind, endet auf '.' oder ' ', reservierter Windows-Name
// (con, prn, aux, nul, com1-9, lpt1-9, auch mit Endung), der reservierte Name der Werksbank (kFactoryBankName,
// ohne Beachtung der Groß-/Kleinschreibung), schon in existingBanks.
juce::String bankNameProblem(const juce::String& name, const juce::StringArray& existingBanks);

// Wahr für einen einzelnen Datei- oder Ordnernamen, der auf jeder Plattform sicher ist.
bool isPortableFileName(const juce::String& name);

// Steuerzeichen entfernt, getrimmt, auf maxLength Zeichen gekürzt (und erneut getrimmt).
juce::String sanitizeName(const juce::String& text, int maxLength);

// Tags: getrimmt, Steuerzeichen entfernt, höchstens kMaxTagLength Zeichen, leere und (ohne
// Beachtung der Groß-/Kleinschreibung) doppelte Tags entfallen (der erste bleibt), höchstens
// kMaxTagsPerPreset Tags.
juce::StringArray sanitizeTags(const juce::StringArray& tags);

// Eine Kopie von params mit id = value (value: Zahl oder bool; sonst wird id entfernt).
juce::var parametersWith(const juce::var& params, const juce::String& id, const juce::var& value);

// Säubert ein Preset wie beim Laden aus einer Datei: Name, Tags, Autor, Beschreibung, Parameter
// (nur Zahlen und bool mit gültiger ID, endlich, geklemmt; neues Objekt), NKS-Seiten, PluginState
// (über sanitize aus PluginState.h).
Preset sanitizePreset(Preset p);

// Zahlen werden mit so vielen Stellen geschrieben (höchstens 17 signifikante), wie zum exakten
// Zurücklesen nötig sind.
//
// Schema (bank.json):
//   { "version": 1, "readOnly": true (nur wenn gesetzt),
//     "presets": [ { "name": "...", "category": "dub-atmospheres", "tags": ["a", ...],
//                    "author": "...", "description": "...",
//                    "parameters": { "<id>": number | bool, ... },
//                    "nksPages": [ ["<id>", ... bis 8], ... ],
//                    "state": { "type": "DubgedriftedState", "props": { ... }, "children": [ ... ] } } ] }
// "state" ist der Baum von toTree(PluginState) als JSON (type, props, children); beim Lesen wird
// er wieder zum ValueTree und geht durch fromTree: ungültige Enum-Werte, Amounts, Reihenfolgen und
// Namen werden dort gesäubert, nichts umgeht das.
juce::String bankToJson(const Bank& bank);

struct BankParseResult
{
    std::optional<Bank> bank; // nullopt bei beschädigten oder zu neuen Daten
    bool tooNew = false;      // "version" ist neuer als kBankVersion
    int skipped = 0;          // Einträge von "presets", die nicht gelesen wurden
};

// Wirft nie. Gelesene Presets sind gesäubert (sanitizePreset). Höchstens kMaxPresetsPerBank
// Presets; Einträge, die kein Objekt sind, keinen Namen haben oder deren "state" unbrauchbar ist,
// entfallen und zählen in `skipped`. Zahlen werden als double geklemmt, bevor sie zu int werden.
// JSON tiefer als kMaxJsonDepth gilt als beschädigt (vor dem Parsen geprüft, der Parser rekursiv).
BankParseResult bankFromJson(const juce::String& json);

// Kanonischer Text von allem, was das Preset klingen lässt: alle Parameter (nach ID sortiert, Zahlen
// mit 17 Stellen, bool als 0/1), Seed, Seed-Modus, Effektreihenfolge, Bypass, alle 32 Slots (Quelle,
// Ziel, Polarität, Amount-Mod, an/aus; der Amount nur für Slot 9..32, weil der der Slots 1..8 aus den
// Parametern kommt), Gruppenschalter und -namen, CC-Zuweisungen. NICHT enthalten (Metadaten): name,
// category, tags, author, description, nksPages. Gleiche Klänge ergeben denselben Text.
juce::String presetFingerprint(const Preset& p);

} // namespace dd
