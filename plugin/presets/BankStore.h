#pragma once
#include <vector>
#include <juce_core/juce_core.h>
#include "plugin/presets/BankFormat.h"

namespace dd {

// Bänke auf der Platte: <root>/<Bank>/bank.json. Hält keinen Cache: jeder Aufruf liest die Dateien
// neu (mehrere Plugin-Instanzen teilen sich den Ordner). Datei-IO nur auf dem aufrufenden
// (Message-)Thread, nie auf dem Audio-Thread. Überschreibt nie eine beschädigte oder zu neue
// bank.json und keine, deren Einträge das Lesen übersprungen hat.
class BankStore
{
public:
    enum class Error
    {
        None,
        InvalidName,
        NameTaken,
        BankMissing,
        BankUnreadable,
        BankTooNew,
        PresetMissing,
        WriteFailed,
        BankFull,                 // kMaxPresetsPerBank erreicht, kein neues Preset
        ArchiveInvalid,           // Import: unsicherer, fremder oder uneinheitlicher Zip-Inhalt
        ArchiveTooLarge,          // Import: über dem Eintrags- oder Größenlimit
        BankHasUnreadableEntries, // Speichern/Löschen: bank.json hat Einträge, die dieser Build überspringt
        ReadOnly,                 // die Bank ist schreibgeschützt (Werksbank oder "readOnly": true)
    };

    struct Result
    {
        Error error = Error::None;
        juce::String message; // Englisch, leer bei Erfolg
        bool ok() const { return error == Error::None; }
    };

    struct LoadedPreset
    {
        Result result;
        Preset preset;
    };

    static constexpr const char* kBankFileName = "bank.json"; // in jedem Bankordner
    static constexpr const char* kFactoryBankName = dd::kFactoryBankName; // reserviert (bankNameProblem)

    explicit BankStore(juce::File root);

    // Dokumente/Dubgedrifted/Presets
    static juce::File defaultRoot();

    // Die mitgelieferte Werksbank aus dem eingebetteten bank.json-Text (Task 18). Leerer, beschädigter
    // oder zu neuer Text ergibt eine leere Liste, sonst genau eine Bank mit readOnly = true (auch wenn
    // der Text es nicht sagt). Der Name der Bank im Browser ist kFactoryBankName.
    static std::vector<Bank> factoryBanks(const juce::String& json);

    juce::File root() const;
    // Wahr für einen Namen, den eine Nutzerbank tragen darf (bankNameProblem ohne Liste: portabel, kein
    // "." / "..", keine Pfadtrenner, nicht der reservierte Name der Werksbank).
    static bool isUsableBankName(const juce::String& bank);
    // <root>/<bank>; für einen unbrauchbaren Namen (siehe isUsableBankName) ein leeres juce::File().
    // Alle Methoden unten prüfen den Namen zuerst: ein unbrauchbarer Name fasst nie eine Datei an
    // (readBank: leeres Ergebnis, loadPreset/savePreset/deletePreset: InvalidName).
    juce::File bankDir(const juce::String& bank) const;

    // Ordner unter root(), die eine bank.json enthalten und einen brauchbaren Namen tragen (ein Ordner
    // "Factory" in jeder Schreibweise wird nicht gelistet: der Name gehört der Werksbank),
    // alphabetisch (ohne Beachtung der Schreibweise).
    juce::StringArray listBanks() const;

    // Prüft bankNameProblem; ein Name, den schon ein Ordner oder eine Datei in root() trägt, ist vergeben.
    // Legt den Ordner und eine bank.json ohne Presets an.
    Result createBank(const juce::String& name);

    // Eine bank.json über kMaxBankJsonBytes (BankArchive.h) wird nicht gelesen und gilt als beschädigt.
    BankParseResult readBank(const juce::String& bank) const;

    // Liest bank.json neu, säubert das Preset (sanitizePreset), prüft den Namen und ersetzt bank.json
    // atomar. Abgelehnt: schreibgeschützte Bank (ReadOnly), beschädigte oder zu neue Datei, Datei mit
    // übersprungenen Einträgen (BankHasUnreadableEntries: Schreiben würde sie löschen). Mit overwrite
    // wird ein Preset gleichen Namens (ohne Beachtung der Schreibweise, erster Treffer) an Ort und
    // Stelle ersetzt, sonst muss der Name neu sein (NameTaken). Ein neuer Name in einer Bank mit
    // kMaxPresetsPerBank Presets: BankFull. Bei jedem Fehler bleibt bank.json unverändert.
    Result savePreset(const juce::String& bank, const Preset& preset, bool overwrite);

    // Entfernt das erste Preset dieses Namens (ohne Beachtung der Schreibweise). Gleiche Schutzregeln
    // wie savePreset (ReadOnly, unlesbare Einträge, beschädigt, zu neu); PresetMissing, wenn es fehlt.
    Result deletePreset(const juce::String& bank, const juce::String& presetName);

    // Erstes Preset, dessen Name (ohne Beachtung der Schreibweise) passt.
    LoadedPreset loadPreset(const juce::String& bank, const juce::String& presetName) const;

    // Fehler für eine bank.json, die fehlt (BankMissing), zu neu (BankTooNew) oder beschädigt
    // (BankUnreadable) ist; None, wenn parsed eine Bank enthält.
    static Result checkParsed(const juce::File& bankFile, const BankParseResult& parsed);
    // checkParsed für die Bank dieses Namens; InvalidName für einen unbrauchbaren Namen.
    Result checkBank(const juce::String& bank, const BankParseResult& parsed) const;

private:
    juce::File rootDir;
};

} // namespace dd
