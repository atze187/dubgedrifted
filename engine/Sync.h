#pragma once

namespace dd {

// Tempo-Sync-Stufe. Reihenfolge des Index: Grundlaengen aufsteigend
// 1/32, 1/16, 1/8, 1/4, 1/2, 1 Bar, 2, 4, 8, 16, 32, 64 Bars (4/4-Takt),
// je Grundlaenge drei Varianten: normal, punktiert (x 1,5), Triole (x 2/3).
// index = grundlaenge * 3 + variante; 36 Stufen. Beispiel: 1/4 = 9, 1/4. = 10, 1/4T = 11.
// Ungueltige Indizes werden auf 0..syncDivisionCount()-1 begrenzt.
//
// VERTRAG des gespeicherten Zustands: dd.lfoN.division, dd.randomN.division und dd.delay.division
// speichern diesen Index (Host-Automation normalisiert ueber die 36 Eintraege). Die Liste ist
// APPEND-ONLY: nie einfuegen, umordnen oder die Laenge aendern. Festgeschrieben in
// tests/test_Sync.cpp und tests/plugin/test_ModContract.cpp.
struct SyncDivision
{
    int index;
};

// Laenge der Stufe in Viertelnoten (1/4 = 1.0, 1 Bar = 4.0).
double syncQuarterNotes(SyncDivision d);

// Laenge der Stufe in Sekunden; liefert 0, wenn bpm nicht endlich oder <= 0 ist.
double syncSeconds(SyncDivision d, double bpm);

int syncDivisionCount();

// Anzeigename, z.B. "1/4", "1/4.", "1/4T", "1 Bar", "8 Bars.", "64 Bars T".
const char* syncDivisionName(int index);

} // namespace dd
