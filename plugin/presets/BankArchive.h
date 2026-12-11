#pragma once
#include <juce_core/juce_core.h>
#include "plugin/presets/BankStore.h"

namespace dd {

constexpr int kMaxArchiveEntries = 2048;
constexpr juce::int64 kMaxArchiveBytes = juce::int64(1024) * 1024 * 1024; // Summe der unkomprimierten Größen
constexpr juce::int64 kMaxBankJsonBytes = juce::int64(32) * 1024 * 1024;   // bank.json allein (wird im Speicher geparst)

struct ArchiveLimits
{
    int maxEntries = kMaxArchiveEntries;
    juce::int64 maxBytes = kMaxArchiveBytes;
    juce::int64 maxBankJsonBytes = kMaxBankJsonBytes;
};

// Schreibt <Bank>/bank.json (und nichts sonst) in zipFile. Ein Bankordnername, den bankNameProblem
// ablehnt, bricht zuerst ab (InvalidName, mit dieser Meldung); eine fehlende, beschädigte oder zu
// neue bank.json ebenso (BankMissing, BankUnreadable, BankTooNew). Das Zip wird in eine temporäre
// Datei neben zipFile geschrieben und erst am Ende darüber verschoben: bei einem Fehler bleibt
// zipFile wie es war.
BankStore::Result exportBank(const BankStore& store, const juce::String& bank, const juce::File& zipFile);

// Importiert ein Zip von jemand anderem (feindliche Eingabe). Bevor etwas in store.root() entsteht,
// wird jeder Eintrag geprüft: genau ein oberster Ordner mit gültigem Bank-Namen (ein "__MACOSX"-Baum
// zählt nicht), entpackt wird nur <top>/bank.json (plus ein Ordnereintrag für <top>); andere Dateien
// direkt in <top>, der "__MACOSX"-Baum und "._*"-Dateien werden übersprungen, jeder andere Ordner
// und jede tiefere Datei wird abgelehnt. Für jeden Eintrag, auch übersprungene: kein "..", ".", keine
// leeren Teile, absoluten Pfade, Laufwerksbuchstaben, Backslashes, Symlinks oder unsicheren Namen;
// keine Duplikate ohne Beachtung der Groß-/Kleinschreibung; höchstens limits.maxEntries Einträge,
// limits.maxBytes deklarierte Bytes insgesamt und limits.maxBankJsonBytes für bank.json
// (ArchiveInvalid, ArchiveTooLarge).
// Danach wird in einen temporären Ordner in store.root() entpackt (ein Eintrag mit mehr oder weniger
// Daten als deklariert wird abgelehnt), bank.json muss parsen (BankTooNew, BankUnreadable), und zuletzt
// wird der Ordner an den Namen des obersten Ordners verschoben, oder "Name (2)", "(3)" ..., wenn der
// vergeben ist; eine vorhandene Bank wird nie angefasst. Bei jedem Fehler bleibt nichts in
// store.root() zurück. importedName bekommt bei Erfolg den endgültigen Namen, sonst bleibt er unverändert.
BankStore::Result importBank(BankStore& store, const juce::File& zipFile, juce::String& importedName,
                             const ArchiveLimits& limits = {});

} // namespace dd
