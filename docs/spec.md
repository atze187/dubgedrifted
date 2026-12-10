# Dubgedrifted – Spezifikation

*Infinite Evolving Atmospheres.* VST3-Instrument für generative Klanglandschaften, Drones und sich entwickelnde Texturen.
Es arbeitet vollständig autonom, rein per MIDI gespielt oder in einer Kombination aus beidem.

**Status der Einträge:**
- **Entschieden** – im Gespräch bestätigt.
- **Annahme** – als Vorschlag genannt und nicht widersprochen. Vor der Umsetzung kurz gegenprüfen.
- **Offen** – noch nicht besprochen.

---

## 1. Projektrahmen

| Thema | Stand | Festlegung |
|---|---|---|
| Format und Plattformen | Entschieden | VST3 auf Windows, macOS und Linux. Kein AU, CLAP oder AAX in Version 1. |
| Framework | Entschieden | JUCE, per CMake `FetchContent` wie in `dubgefahren` und `dubcycling`. Version aus dem dortigen Pin übernehmen (noch nachsehen). Tests mit Catch2. |
| Lizenz | Entschieden | AGPL-3.0, wie die Schwesterprojekte (JUCE steht ebenfalls unter AGPL-3.0). Eingebundene Libs müssen kompatibel sein. |
| Projektstruktur | Annahme | Wie die Schwesterprojekte: `engine/`, `plugin/`, `tests/`, `tools/`, `docs/`, `build.ps1`, `CMakePresets.json`. |
| Validierung | Entschieden (CLAUDE.md) | `tools/vst3validator` (Presets für windows/macos/linux), `build.ps1 validate` mit Steinberg-Validator und pluginval (Strictness 5), Validierung in der CI auf jeder Plattform vor dem Packaging. Linux: `libgtk-3-dev libgtkmm-3.0-dev`, Validator und pluginval unter `xvfb-run`. |

---

## 2. Stimmenmodell

**Entschieden: paraphon, 4 Stimmen.** Es gibt eine gemeinsame Signalkette hinter den vier Oszillatoren. Filter, Envelope und Modulation existieren je einmal.

### Oszillator-Modi (pro Oszillator)

| Modus | Verhalten |
|---|---|
| AUTO | Läuft permanent, ignoriert MIDI-Noten. |
| MIDI | Wird nur per MIDI-Note gespielt. Der Pegel wird von der globalen Envelope geformt. |
| BOTH | Läuft permanent. Eine gehaltene Note ersetzt die feste Tonhöhe. **Der Pegel bleibt konstant**, auch beim Loslassen. Die Envelope wirkt nicht darauf. |

### Notenverteilung

- Eine neue Note geht an den **ersten freien** Oszillator im Modus MIDI oder BOTH. AUTO-Oszillatoren werden übersprungen.
- Sind alle belegt, wird die **älteste Note gestohlen**.
- Beispiel: OSC1 = AUTO, OSC2 = AUTO, OSC3 = BOTH, OSC4 = MIDI ergibt zwei spielbare Stimmen (OSC3, OSC4).
- Beim Stehlen einer Note wird kurz ausgeblendet (Idee: schneller `kill()` mit etwa 5 ms wie in `dubgefahren/engine/Envelope.cpp`).

### Globale MIDI-Werte

- Velocity, Aftertouch und Release Velocity gelten **global**, mit dem Wert der **zuletzt gespielten Note**. (Annahme, siehe Abschnitt 2 des Gesprächs.)
- Pitch Bend wirkt nicht fest auf AUTO-Oszillatoren. Wer das möchte, routet Pitch Bend → Pitch über die Matrix.

### Tonhöhe der AUTO-Oszillatoren

- Fester Wert pro Oszillator in Halbtönen und Cent, plus ein **globaler Root-Parameter**. (Annahme)
- Bei BOTH ersetzt die gehaltene Note die feste Tonhöhe. Nach dem Loslassen kehrt der Oszillator zur festen Tonhöhe zurück.

### MIDI ein- und ausschalten

- Noten pro Oszillator: über den Modus AUTO / MIDI / BOTH. Kein zusätzlicher Schalter.
- MIDI als Modulationsquelle: pro Routing in der Matrix. Kein zusätzlicher "MIDI-Mod"-Schalter in Version 1.

---

## 3. Audiopfad

```
OSC 1..4 → MIXER → [ FILTER | TEXTURE | DUB DELAY | REVERB+SHIMMER ] → OUTPUT → LIMITER
                      \_______ frei anordenbar _______/
```

**Entschieden: Die Reihenfolge der vier Effektblöcke ist frei** (24 Möglichkeiten). Standard ist die Reihenfolge des Konzepts (Filter, Texture, Dub Delay, Reverb + Shimmer).

- Oszillatoren und Mixer stehen immer am Anfang. Output und Limiter stehen immer am Ende.
- Die Reihenfolge wird im Preset gespeichert und **nicht moduliert**.
- Umschalten mit kurzem Crossfade (etwa 50 bis 100 ms), Delay- und Hallfahnen laufen weiter.
- Reverb und Shimmer bleiben ein gemeinsamer Block (parallel).
- Bedienung per Drag-and-Drop der vier Blöcke.
- **Mixer (entschieden):** pro Oszillator Level, Pan und Mute (kein Solo). Level und Pan sind Matrix-Ziele (Pan ist eine Ergänzung gegenüber dem Konzept). Kein Mixer-Master, der Gesamtpegel läuft über Output-Volume.

### 3.1 Oszillatoren

- Wellenformen: Sine, Triangle, Saw, Square, Noise. Später: Wavetable und weitere Texture-Quellen (die Oszillator-Schnittstelle soll das erlauben).
- Basis: `dubgefahren/engine/Oscillator.*` (PolyBLEP für Saw und Square, Frequenz pro Sample übergebbar).
- Anpassungen gegenüber dem Vorbild:
  - **Noise** ergänzen.
  - **Wave Shape** als Modulationsziel: stufenloses Überblenden zwischen den Wellenformen (Annahme: Sine → Triangle → Saw → Square), zusätzlich Pulsbreite.
  - Phase als `double` (Schwebungen von 0,01 Hz).
  - Triangle bleibt vorerst nicht bandbegrenzt.
- **Stereo Width (Entschieden):** Phasenversatz zwischen links und rechts pro Oszillator, **begrenzt auf etwa 120°**. Unisono mit verstimmten Instanzen ist eine mögliche spätere Erweiterung.
- Der Output-Regler Width wirkt als Mid/Side-Breite am Ende der Kette, unabhängig davon.

### 3.2 Filter

- State-Variable-Filter, 12 dB, Modi Lowpass, Highpass, Bandpass, Notch (stufenlos überblendbar). Resonanz, Drive, Mix. (Annahme)
- Basis: `dubgefahren/engine/SvFilter.*` (TPT, LP → BP → HP). **Notch ergänzen** (Mischung aus LP und HP). Drive und Mix kommen neu dazu.
- Modulation im Kontrollraster (etwa alle 16 Samples) mit Interpolation, weil `setParams` einen `tan()`-Aufruf enthält.

### 3.3 Texture

- **Saturation:** `dubgefahren/engine/Saturator.*` übernehmen (ADAA, Bias, DC-Blocker). Dort ist nur ein Zustand vorhanden, also zwei Instanzen für Stereo.
- **Resonator:** Comb-Filter mit Frequenz und Feedback. Die Frequenz folgt **nicht** der MIDI-Note (Tracking über die Matrix möglich). (Annahme)
- **Bitcrusher (entschieden: Teil von Texture):** Bit-Tiefe, Sample-Rate-Reduktion (Sample-and-Hold) und Mix. Basis ist `dubcycling/engine/fx/Bitcrush.*` (Quantisierung mit Mid-Tread, damit Stille exakt 0 bleibt, Mix mit 10 ms Glättung, Haltezeit 1 bis 64 Samples). Anpassungen: die Haltezeit wird als **Bruchteil** über einen Phasenakkumulator geführt statt in ganzen Samples, damit Modulation der Rate nicht stufig klingt, und Bit-Tiefe wird weich interpoliert. Der Bitcrusher arbeitet bewusst **ohne** Oversampling (das Aliasing ist gewollt).
- Dank ADAA ist beim Saturator **kein Oversampling** nötig. Der Resonator ist linear und braucht es ebenfalls nicht.

### 3.4 Dub Delay

- **Entschieden: `dubgefahren/engine/TapeDelay.*` wird übernommen.**
  - Tape-Charakter, Zeit bis 10 s mit trägem Gleiten, Feedback 0 bis 110 % mit Soft-Clipper, Tone-Tiefpass (500 Hz bis 12 kHz), Wow/Flutter, Bandrauschen.
  - Host-Sync-Notenwerte aus `FxParams` (13 Werte), kein Ping-Pong und kein Hochpass-Regler in Version 1.
- Anpassung: Zufallsgenerator aus dem Preset-Seed ableiten.
- Matrix-Ziele: Time, Feedback, Wet/Dry, Filter (Tone), Mod Depth (Wow).

### 3.5 Reverb und Shimmer

- **Reverb:** FDN-Hall mit Size, Decay, Damping, Mix und **Freeze** (hält den Hall unendlich, **entschieden**). (Algorithmus ist eine Annahme.)
- **Shimmer: parallel zum Reverb (entschieden)**, mit eigenem Hallzweig und Pitch-Shift-Feedback. Parameter: Amount, Mix, Feedback, Pitch Shift (frei in Halbtönen, Standard +12, granular), Diffusion, Tone.
- In `dubgefahren` gibt es nur einen Spring-Reverb, der Hall und der Shimmer werden neu gebaut.

### 3.6 Output

- Pan, Width, Volume.
- **Limiter** immer am Ende: `dubgefahren/engine/Limiter.h` (Peak-Limiter, Decke −0,3 dBFS, 100 ms Release, stereo-verkoppelt).
- Delay und Shimmer begrenzen ihr Feedback zusätzlich intern.

---

## 4. Modulation

### 4.1 Quellen

| Quelle | Stand | Festlegung |
|---|---|---|
| LFO 1 bis 4 | Entschieden | Siehe 4.2. |
| Drift | Annahme | **4 Instanzen**, langsamer Random Walk. Parameter: Rate, Range, Glättung. Wert bleibt in −1 bis +1 und klebt nicht an den Rändern. Eigener Zufallsstrom pro Instanz aus dem Preset-Seed. |
| Random | Annahme | **2 Instanzen**, wahlweise Sample & Hold (gestuft) oder geglättet (Slew). Takt über Hz oder Tempo Sync, optional per MIDI-Note getriggert. |
| Envelope | Entschieden | **1 globale AHDSR**, legato (startet bei der ersten Note, triggert bei weiteren nicht neu), **kein Loop**. **Steuert fest den Pegel der Oszillatoren im Modus MIDI** und ist zusätzlich Matrix-Quelle. Läuft nur durch MIDI-Noten. Neu zu schreiben, die Envelope in `dubgefahren` kennt nur A und R. |
| MIDI | Teilweise offen | Note, Velocity, Release Velocity, Aftertouch, Mod Wheel, Pitch Bend, frei zuweisbare CCs. **CC-Slots (entschieden):** 8 frei zuweisbare CC-Slots als Matrix-Quellen (CC 1 bis 127 wählbar, Mod Wheel hat eine eigene Quelle) mit **MIDI-Learn** (Klick auf "Learn", der nächste eingehende CC wird übernommen). CC-Werte werden mit etwa 10 ms geglättet. |

### 4.2 LFO

Jeder LFO hat: Shape, Rate, Sync, Depth, Phase und die drei Drift-Regler (4.3).

- **Wellenformen:** Sine, Triangle, Saw Up, Saw Down, Square, Random, Sample & Hold. (Der vorhandene `Lfo` in `dubgefahren` ist zu einfach und wird neu geschrieben. Nur die Seed-Ableitung wird wiederverwendet.)
- **Rate-Einheit:** Hz oder Tempo Sync, getrennte Auswahl. Hz bis nach unten etwa 0,001 Hz (Annahme).
- **Tempo Sync:** Notenwerte von 1/32 bis **64 Takte** (**entschieden**), jeweils normal, punktiert und als Triole. Wichtige lange Werte: 1, 2, 4, 8, 16, 32, 64 Takte.
- **Host Lock** (An/Aus): Aus, der LFO läuft frei ab dem Laden. An, die Phase folgt der Transportposition. Beide Schalter sind unabhängig, alle vier Kombinationen gelten.
- Bei Transportsprüngen **gleitet** die Phase nach (einige hundert Millisekunden, **entschieden**).
- **Retrigger** bei neuer Note: pro LFO einstellbar, Standard aus.
- Ausgabe unipolar oder bipolar je nach Routing (siehe 4.4).

### 4.3 Relative Randomness (Alleinstellungsmerkmal)

**Entschieden: drei Regler pro LFO**, jeweils 0 bis 100 %:

| Regler | Wirkung (Startwerte, am Gehör nachzujustieren) |
|---|---|
| **Rate Drift** | Rate schwankt um den Einstellwert, bei 100 % um den Faktor 0,5 bis 2 (eine Oktave nach unten und oben). Der Faktor ist unabhängig von der Rate, das macht es "relativ zur Geschwindigkeit". |
| **Depth Drift** | Tiefe schwankt zwischen 50 % und 100 % des Einstellwerts, nie größer als der Regler. |
| **Shape Drift** | Die Form wird langsam zu einer **benachbarten** Wellenform gemorpht (z. B. Sine ↔ Triangle, Saw Up ↔ Saw Down). Die Grundform bleibt erkennbar. Random und Sample & Hold sind ausgenommen. |

- Alle drei sind gefilterte Zufallswerte (langsamer Random Walk), keine Sprünge. Die Geschwindigkeit der Drifts ist an die LFO-Rate gekoppelt.
- Jeder LFO hat seinen eigenen Zufallsstrom, abgeleitet vom Preset-Seed.
- Die Gruppe heißt "Relative Randomness". Ein zusätzlicher Hauptregler, der alle drei bewegt, ist **nicht** vorgesehen (kann später ergänzt werden).

### 4.4 Modulationsmatrix

**Entschieden:**

- **32 Slots**.
- Pro Routing: Quelle, Ziel, **Amount von −100 % bis +100 %** (bipolar möglich).
- Der **Amount eines Routings ist selbst modulierbar** (z. B. Mod Wheel regelt, wie stark ein LFO den Cutoff bewegt).
- **Modulator auf Modulator** ist möglich. Daher gehören **LFO-Rate, -Depth und -Phase** (und Drift-Parameter) zu den Zielen. Das war im ursprünglichen Konzept nicht enthalten.
- Auswertung im **Kontrollraster** (etwa alle 16 Samples) mit Interpolation.

**Ziele** (wie im Konzept):

| Block | Ziele |
|---|---|
| Oszillatoren | Pitch, Fine Tune, Level, Stereo Width, Wave Shape |
| Filter | Cutoff, Resonance, Drive, Mix |
| Texture | Saturation Amount, Resonator Frequency, Resonator Feedback, Bit Depth, Crush Rate, Crush Mix, Mix |
| Dub Delay | Time, Feedback, Wet/Dry, Filter, Mod Depth |
| Reverb | Size, Decay, Damping, Mix |
| Shimmer | Amount, Mix, Feedback, Pitch Shift, Diffusion, Tone |
| Output | Pan, Width, Volume |
| Modulatoren (neu) | LFO Rate, Depth, Phase; Drift-Parameter |

**Wave Shape (entschieden):**
- Bei Sine, Triangle, Saw und Square überblendet der Wert stufenlos durch die Reihe Sine → Triangle → Saw → Square.
- Bei Noise steuert er die **Farbe** (Tiefpass über das Rauschen, von dunkel bis hell).
- Zusätzlich gibt es eine **feste Auswahl** der fünf Wellenformen (Sine, Triangle, Saw, Square, Noise), damit sie direkt anwählbar bleiben. Wave Shape verschiebt die Basis, die die Auswahl bestimmt.

**Offen:** Glättung der Delay-Zeit-Modulation (das Gleiten im TapeDelay deckt das teilweise ab).

---

## 5. Generatives Verhalten

- **Version 1:** Evolution entsteht durch **Modulation und Pitch-Drift**. Drift auf Pitch/Fine Tune lässt die Oszillatoren gegeneinander schweben.
- **Später (nicht Teil von Version 1):** Ein **Note-Generator** (Skalen, Wahrscheinlichkeit, Intervalle), der sich über Pitch und Fine Tune in die Matrix einhängen kann.
- **Start:** Ein Preset mit AUTO-Oszillatoren beginnt **sofort beim Laden und Abspielen**, ohne MIDI.
- **Seed:** Jedes Preset speichert einen **festen Seed** für Drift, Random, Relative Randomness und das Delay-Rauschen. Das Ergebnis ist reproduzierbar, Echtzeit und Offline-Bounce stimmen überein. Optional gibt es einen Schalter "zufälliger Seed beim Laden".
- **Pegelsicherheit:** Soft-Limiter am Ausgang, interne Feedback-Begrenzung in Delay und Shimmer.
- **Kein** Morphing oder Snapshots zwischen Presets.

---

## 6. Wiederverwendung aus `dubgefahren`

| Baustein | Entscheidung |
|---|---|
| TapeDelay | Übernehmen (Seed anpassen). |
| SvFilter | Übernehmen, Notch ergänzen. |
| Saturator | Übernehmen (zwei Instanzen für Stereo). |
| Limiter | Übernehmen. |
| Oscillator | Als Basis übernehmen, erweitern (siehe 3.1). |
| Lfo | Nur Seed-Ableitung, sonst neu. |
| Envelope | Neu schreiben (AHDSR). |
| SpringReverb | Nicht verwendet. |

**Neu zu bauen:** LFO, Drift, Random, AHDSR-Envelope, Matrix, Resonator, FDN-Hall mit Freeze, Shimmer, Mixer, Stereo-Phasenversatz, Mid/Side-Width.

---

## 7. Offene Blöcke

### 7.1 UI und Bedienung

**Optik (entschieden):** Orientierung an `dubcycling/plugin/ui` (`PanelLook`): dunkle flache Flächen, 1-px-Rahmen, Monospace-Großbuchstaben, LCD-Anzeigen in Amber auf Fast-Schwarz, ein blauer Akzent, Regler als Reihe von LED-Segmenten (bipolar mit Mittelmarke). Es geht dabei um das Aussehen. Das Verhalten wird hier separat festgelegt.

**Matrix (entschieden):**
- Zuweisung über **Slots wie in Serums Matrix**, eine Zeile pro Routing. Kein Ziehen auf Regler in Version 1.
- Spalten: Nummer (Klick schaltet den Slot an/aus), Source, Amount (bipolarer Segmentregler), Destination (gruppiert nach Block), Amount-Mod (optionale zweite Quelle), Polarität (Schalter pro Slot: Quelle unipolar/bipolar).
- **4 Tabs mit je 8 Slots**, jeder Tab **benennbar** (Doppelklick auf den Reiter, Standardnamen A bis D, im Preset gespeichert), plus ein fünfter Reiter **"Alle"** (alle belegten Slots untereinander, ohne leere).
- Die Gruppe ist nur eine Anzeige-Ordnung ohne Einfluss auf den Klang.
- Pro Tab ein **Gruppen-Schalter** (alle 8 Slots stumm, ohne sie zu löschen) und eine **Belegungsanzeige** am Reiter.
- Doppelklick auf eine Zeile leert den Slot.

**Host-Automation (entschieden):** Klangparameter (Oszillatoren, Effekte, LFO-Regler, Envelope) plus die **Amounts der 8 Slots aus Tab A**. Die Amounts der übrigen Slots sind nicht automatisierbar.

**Annahmen (nicht ausdrücklich bestätigt):**
- Keine Curve pro Routing in Version 1.
- Jeder der vier Effektblöcke ist einzeln ein- und ausschaltbar (Bypass).
- Preset-Wechsel: harter Wechsel mit kurzer Ausblendung, Rückfrage bei ungespeicherten Änderungen (wie `PresetBar` in dubcycling).
- Umordnen der Effektblöcke per Drag-and-Drop, Änderung erst beim Loslassen (Vorbild `FxList` und `FxOrder` in dubcycling).
- Modulierte Regler zeigen den modulierten Wert live (heller Streifen auf dem Segmentregler).
- Scopes pro LFO, Drift und Random. Bei sehr langsamen Quellen ein Positionspunkt statt eines Verlaufs. UI-Timer etwa 30 Hz, Werte aus dem Audiothread über Atomics.
- Reglerverhalten: Shift für fein, Doppelklick für Standardwert, Mausrad, Rate logarithmisch (im Sync-Modus Stufen).
- Fenster skalierbar, Startgröße etwa 1200 × 760 (dubcycling: 900 × 660, Grenzen bis 1800 × 1400).
- Kein Undo/Redo in Version 1. Tooltips mit Parametername und Wert.

**Oszillator-Anzeige (entschieden):** Tonhöhe in Halbtönen und Cent mit Notenname (C3 usw., bezogen auf den globalen Root). Bei MIDI und BOTH zusätzlich die aktuell gespielte Note.

**Ansichten (entschieden):** Das Plugin hat eine **Edit-Ansicht** und eine **Performance-Ansicht**. Die Performance-Ansicht visualisiert das Signal in geeigneter Form.

**Edit-Ansicht, erster Entwurf** (etwa 1200 × 760):

```
┌─────────────────────────────────────────────────────────────┐
│ Logo   [PresetBar: Bank | Preset | Save ...]   CPU          │
├───────────────────────────────┬─────────────────────────────┤
│ OSC 1  OSC 2  OSC 3  OSC 4    │ EFFEKTKETTE (4 Blöcke,      │
│ (Wave, Modus, Pitch, Level,   │ Reihenfolge per Drag, mit   │
│  Pan, Width, ...)             │ Bypass; ausgewählter Block  │
│                               │ zeigt seine Regler)         │
├───────────────────────────────┴─────────────────────────────┤
│ MODULATION  [LFO 1-4 | Drift | Random | Envelope]           │
│ MATRIX      [A | B | C | D | Alle]  8 Zeilen sichtbar       │
└─────────────────────────────────────────────────────────────┘
```

**Performance-Ansicht (entschieden: Anzeige und Regler):** Sie zeigt das Signal und bietet eine kleine Auswahl an Reglern für den Live-Einsatz.
- **Anzeige:** Spektrum, Stereobild (Vektorskop) und ein langsam scrollendes Spektrogramm über 60 Sekunden, dazu ein Streifen mit den aktiven Modulationsquellen (LFOs, Drift, Random, Envelope als kleine Kurven). Der Modulationsstreifen ist weiterhin eine Annahme.
- **Darstellung (entschieden): alle drei Graphen als Zellenraster mit identischer Zellengröße.** Raster 5 px, Zelle 4 px, Abstand 1 px (eine gemeinsame Konstante, im Fenster mit der Skalierung mitwachsend). Leere Zellen werden als dunkle Felder gezeichnet (LED-Matrix-Look).
  - **Spektrum:** 90 Bänder (logarithmisch verteilt) × 24 Segmente, Farbverlauf Blau, Amber, Rot, einzelne Peak-Hold-Zelle in Amber, darunter 3 Zeilen für die Frequenzbeschriftung (100, 1k, 10k).
  - **Spektrogramm:** 90 Spalten × 30 Zeilen über 60 s (eine Spalte etwa 0,67 s), Farbe in sechs Stufen, aktuelle Spalte in Amber, pro Update wird eine Spalte ergänzt und das Bild verschoben.
  - **Stereobild:** 36 × 36 Zellen, die heller werden, wenn Samples hineinfallen, und danach verblassen (Phosphor-Nachleuchten), Achsen als schwache Zellen.
  - Die Anzeige rechnet **nichts**, wenn das Fenster nicht sichtbar ist oder die Edit-Ansicht offen ist.
- **Regler** (Annahme, feste Auswahl): Output-Volume, Delay-Feedback, Reverb-Mix, Shimmer-Mix, Filter-Cutoff, Reverb-Freeze (Schalter), Oszillator-Modus (AUTO / MIDI / BOTH) pro Oszillator und Bypass der vier Effektblöcke.
- Die Regler sind nicht frei wählbar. Eine Zuordnungsoberfläche kann später ergänzt werden.
- Die Daten für die Anzeige kommen vom Audiothread über lock-freie Puffer, die Berechnung (FFT) läuft im UI-Thread.

**Offen:** genaues Layout der übrigen Performance-Ansicht (Modulationsstreifen, Regler).

### 7.2 Presets und NKS

**Bank-System (entschieden):** Das Bank-System aus `dubcycling/plugin/presets` (`BankStore`, `BankFormat`, `BankArchive`) wird übernommen und angepasst.

- **Bleibt:** Bankstruktur `<Root>/<Bank>/bank.json` mit mehreren Presets pro Bank, Versionierung (ältere Versionen werden gelesen und mit Standardwerten ergänzt, neuere abgelehnt), die Absicherung (portable Namen, Längen- und Tiefenlimits, Begrenzen der Zahlen, beschädigte Einträge überspringen, nie überschreiben), Zahlen mit bis zu 17 Stellen, `presetFingerprint` für "ungespeicherte Änderungen", ZIP-Import und -Export (atomar, gegen feindliche Archive abgesichert).
- **Fällt weg:** alles zu Samples (`samples/`, Pfade, `SampleMissing`, `SampleNameInvalid`) und alles Loop-, Regions-, Pass- und Rule-spezifische. Das ZIP enthält nur noch `bank.json`.
- **Neu:** Metadaten pro Preset (Kategorie, Tags, optional Autor und Beschreibung); Preset-Inhalt mit allen Parametern, Seed, Seed-Modus (fest oder zufällig beim Laden), Effektreihenfolge, den vier Gruppennamen und den 32 Slots der Matrix; Parameter-Reihenfolge für NKS (8er-Seiten) als vorbereitetes Metadatum.
- Ablage: `Dokumente/Dubgedrifted/Presets` (analog `BankStore::defaultRoot()`).
- **Kategorien** stehen in den Metadaten, nicht in Ordnern. Eine Bank enthält Presets aller Kategorien, der Browser filtert nach Kategorie und Tag.
- **Werkspresets** sind eine **eigene, schreibgeschützte Bank**, die mit dem Plugin installiert wird. Nutzer können Presets daraus in eine eigene Bank kopieren. Alle Nutzer-Presets liegen in eigenen Bänken.
- **Umfang zum Start:** etwa **20 bis 30** Werkspresets, mindestens 3 bis 4 pro Kategorie.
- **Preset-Browser:** Basis ist die `PresetBar` aus dubcycling, ergänzt um Kategorie-Filter, Tag-Filter, Suche und Vor/Zurück-Tasten.

**Kategorien (fest):** Atmospheres, Drones, Dub Atmospheres, Shimmer Spaces, Rhythmic Motion, Experimental.

**Tags (frei vergebbar, Vorschlagsliste):** Ambient, Drone, Dub, Shimmer, Dark, Bright, Slow, Rhythmic, Experimental, Generative.

**Namen aus dem Konzept:** Frozen Horizon, Endless Fog, Arctic Sleep, Deep Reactor, Black Resonance, Echo Clouds, Dub Nebula, Feedback Rain, Crystal Bloom, Frozen Choir, Quantum Delay, Controlled Chaos. Für "Rhythmic Motion" gibt es noch keinen Namen.

**NKS (entschieden): nicht Teil von Version 1.** Gründe: Lizenzbedingungen des NKS-SDK sind mit AGPL-3.0 noch zu prüfen, Komplete Kontrol und Maschine laufen nur unter Windows und macOS, es braucht Preview-Audio, Parameter-Seiten und Metadaten pro Preset. Vorbereitet werden die Metadaten (Kategorie, Tags, Parameter-Reihenfolge in 8er-Seiten), damit die Umstellung später ein Exportschritt ist.

### 7.3 Qualität und Projektsetup

**Entschieden:**
- **CPU-Ziel:** Eine Instanz bleibt unter etwa **10 % eines Kerns** bei 48 kHz und 256 Samples Puffer auf einem durchschnittlichen Rechner. Größte Posten sind Shimmer (Pitch Shifter) und FDN-Hall.
- **CpuMeter** aus `dubcycling/plugin/ui/CpuMeter.*` wird übernommen und in die UI eingebaut.
- **Releases wie in dubcycling:** GitHub-Release mit gepackten Artefakten für Windows, macOS und Linux (`.github/workflows/release.yml` bei `v*`-Tags: Build, Tests, Steinberg-Validator und pluginval Level 5, dann Packaging).
- **JUCE 8.0.15** (Pin von dubcycling) und Catch2 per `FetchContent`.

**Annahmen:**
- **Sample-Rates:** 44,1 bis 192 kHz. Alle Zeitkonstanten in Sekunden statt in Samples. Getestet bei 44,1, 48 und 96 kHz.
- **Latenz:** möglichst 0, dem Host wird keine gemeldet (der Shimmer arbeitet im Feedback eines Hallzweigs).
- **Projektstruktur:** wie dubcycling (`engine/`, `plugin/`, `tests/`, `tools/`, `docs/`, `build.ps1` mit `configure`, `build`, `test`, `validate`, `all`, `CMakePresets.json` für Windows, macOS, Linux).
- **CI:** `.github/workflows/build.yml` (Build und Tests bei jedem Push und Pull Request) und `release.yml`, beide auf allen drei Plattformen.
- **Tests:** Unit-Tests für die Engine-Bausteine (Filter, Delay, LFO, Matrix) und **Determinismus-Tests** (gleicher Seed liefert bit-genau dasselbe Audio, auch bei verschiedenen Puffergrößen).

**Offen:** Name und Branding (Prüfung von Marke und Domain liegt bei dir).
