# Dubgedrifted – Spezifikation

*Infinite Evolving Atmospheres.* VST3-Instrument für generative Klanglandschaften, Drones und sich entwickelnde Texturen.
Es arbeitet vollständig autonom, rein per MIDI gespielt oder in einer Kombination aus beidem.

**Status der Einträge:**
- **Entschieden** – im Gespräch bestätigt.
- **Annahme** – als Vorschlag genannt und nicht widersprochen. Vor der Umsetzung kurz gegenprüfen.
- **Offen** – noch nicht besprochen oder erst mit Hörtests bzw. im Host zu klären.

**Stand der Umsetzung (Version 1):** Alle Blöcke dieser Spezifikation sind gebaut. Einträge, die sich beim Bauen als
beschlossen erwiesen oder per Entscheidung im Verlauf geändert wurden, sind entsprechend markiert. Wo das Gebaute vom
Ursprungstext abweicht, steht es am jeweiligen Eintrag und gesammelt am Ende unter "Abweichungen von der
ursprünglichen Planung". Offen bleiben nur Punkte, die Hörtests oder einen echten Host brauchen.

---

## 1. Projektrahmen

| Thema | Stand | Festlegung |
|---|---|---|
| Format und Plattformen | Entschieden | VST3 auf Windows, macOS und Linux. Kein AU, CLAP oder AAX in Version 1. |
| Framework | Entschieden | JUCE, per CMake `FetchContent` wie in `dubgefahren` und `dubcycling`. Gebaut mit JUCE 8.0.15 und Catch2 v3.16.0 (Pins in `CMakeLists.txt`). Tests mit Catch2. |
| Lizenz | Entschieden | AGPL-3.0, wie die Schwesterprojekte (JUCE steht ebenfalls unter AGPL-3.0). Eingebundene Libs müssen kompatibel sein. |
| Projektstruktur | Entschieden | Wie die Schwesterprojekte: `engine/`, `plugin/`, `tests/`, `tools/`, `docs/`, `build.ps1`, `CMakePresets.json`. |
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

- Velocity, Aftertouch und Release Velocity gelten **global**, mit dem Wert der **zuletzt gespielten Note**. (Annahme, so umgesetzt.)
- **Pitch Bend (entschieden, gebaut):** Das Pitchrad ist fest auf **MIDI- und BOTH-Oszillatoren** verdrahtet, **±2 Halbtöne**, geglättet (wie die übrigen MIDI-Werte, am 16-Sample-Raster) und mit der Tonhöhe interpoliert. Bei BOTH gilt der Bend nur, solange eine Note gehalten wird (die Note ersetzt die feste Tonhöhe, der feste Ton klingt unverbogen); bei MIDI gilt er ab der ersten Note, auch in der Release-Fahne. **AUTO-Oszillatoren bleiben unberührt.** Zusätzlich bleibt Pitch Bend eine Matrix-Quelle (4.1) und wirkt dann zusätzlich zum festen Bend; wer ihn also auf einen Pitch routet, bendet doppelt (das ist gewollt, zum Beispiel für einen größeren Umfang).

### Tonhöhe der AUTO-Oszillatoren

- Fester Wert pro Oszillator in Halbtönen und Cent, plus ein **globaler Root-Parameter** (`dd.global.root`). (Annahme, so umgesetzt.)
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
- Umschalten (**gebaut**): kein Crossfade, sondern ein **Ducking der Kette um 2 × 40 ms** (der Ausgang der Effektkette blendet in 40 ms auf 0 aus und nach dem Wechsel in 40 ms wieder ein); Delay- und Hallfahnen laufen weiter.
- Reverb und Shimmer bleiben ein gemeinsamer Block (parallel).
- Bedienung per Drag-and-Drop der vier Blöcke.
- **Mixer (entschieden):** pro Oszillator Level, Pan und Mute (kein Solo). Level und Pan sind Matrix-Ziele (Pan ist eine Ergänzung gegenüber dem Konzept). Kein Mixer-Master, der Gesamtpegel läuft über Output-Volume.

### 3.1 Oszillatoren

- Wellenformen: Sine, Triangle, Saw, Square, Noise. Später: Wavetable und weitere Texture-Quellen (die Oszillator-Schnittstelle soll das erlauben).
- Basis: `dubgefahren/engine/Oscillator.*` (PolyBLEP für Saw und Square, Frequenz pro Sample übergebbar).
- Anpassungen gegenüber dem Vorbild:
  - **Noise** ergänzen.
  - **Wave Shape** als Modulationsziel: stufenloses Überblenden zwischen den Wellenformen (Sine → Triangle → Saw → Square, gebaut).
  - **Pulsbreite: in Version 1 zurückgestellt (Entschieden).** Der Square bleibt fest bei 50 % Tastverhältnis, es gibt weder einen Parameter noch ein Matrix-Ziel dafür. Nachrüsten heißt: Parameter `pulseWidth` einführen und die zweite Flanke bei `p + pw` setzen.
  - Phase als `double` (Schwebungen von 0,01 Hz).
  - Triangle bleibt vorerst nicht bandbegrenzt.
- **Stereo Width (Entschieden):** Phasenversatz zwischen links und rechts pro Oszillator, **begrenzt auf etwa 120°**. Unisono mit verstimmten Instanzen ist eine mögliche spätere Erweiterung.
- Der Output-Regler Width wirkt als Mid/Side-Breite am Ende der Kette, unabhängig davon.

### 3.2 Filter

- State-Variable-Filter, 12 dB, Modi Lowpass, Highpass, Bandpass, Notch (stufenlos überblendbar, ein Regler `Type`). Resonanz, Drive, Mix. (Umgesetzt wie beschrieben.)
- Basis: `dubgefahren/engine/SvFilter.*` (TPT, LP → BP → HP). **Notch ergänzen** (Mischung aus LP und HP). Drive und Mix kommen neu dazu.
- Modulation im Kontrollraster (etwa alle 16 Samples) mit Interpolation, weil `setParams` einen `tan()`-Aufruf enthält.

### 3.3 Texture

- **Saturation:** `dubgefahren/engine/Saturator.*` übernehmen (ADAA, Bias, DC-Blocker). Dort ist nur ein Zustand vorhanden, also zwei Instanzen für Stereo.
- **Resonator:** Comb-Filter mit Frequenz und Feedback. Die Frequenz folgt **nicht** der MIDI-Note (Tracking über die Matrix möglich). (Annahme)
- **Bitcrusher (entschieden: Teil von Texture):** Bit-Tiefe, Sample-Rate-Reduktion (Sample-and-Hold) und Mix. Basis ist `dubcycling/engine/fx/Bitcrush.*` (Quantisierung mit Mid-Tread, damit Stille exakt 0 bleibt, Mix mit 10 ms Glättung, Haltezeit 1 bis 64 Samples). Anpassungen: die Haltezeit wird als **Bruchteil** über einen Phasenakkumulator geführt statt in ganzen Samples, damit Modulation der Rate nicht stufig klingt, und Bit-Tiefe wird weich interpoliert. Der Bitcrusher arbeitet bewusst **ohne** Oversampling (das Aliasing ist gewollt).
- Dank ADAA ist beim Saturator **kein Oversampling** nötig. Der Resonator ist linear und braucht es ebenfalls nicht.
- **Offen (Hörtest):** Die Annahme "ADAA genügt" ist nicht bestätigt. ADAA erster Ordnung unterdrückt Aliasing bei hartem Clipping nur begrenzt (gemessen: bei Drive 1 reicht der Aliasing-Abstand nur bis etwa −14 dB, bei geringer Aussteuerung und Drive 0,3 bis etwa −65 dB; der ursprünglich geplante Test mit −50 dB bei Drive 1 ist mit ADAA erster Ordnung nicht erreichbar). Klingt starker Drive im Hörtest zu rau, wird **2fach-Oversampling nur um den Saturator** nachgerüstet (Kosten: CPU).
- Bitcrusher-Rate: die Haltezeit wird als Bruchteil geführt (wie beschrieben). Die Modulation der Rate erzeugt keine neuen Spektrallinien über die statischen Fälle hinaus (gemessen), das Aliasing des Crushers selbst bleibt gewollt.

### 3.4 Dub Delay

- **Entschieden: `dubgefahren/engine/TapeDelay.*` wird übernommen.**
  - Tape-Charakter, Zeit bis 10 s mit trägem Gleiten, Feedback 0 bis 110 % mit Soft-Clipper, Tone-Tiefpass (500 Hz bis 12 kHz), Wow/Flutter, Bandrauschen.
  - Host-Sync-Notenwerte: **gebaut ist die gesamte Liste der 36 Stufen** wie bei den LFOs (1/32 bis 64 Bars, normal, punktiert, Triole), nicht die 13 Werte aus `FxParams`. Die Delay-Zeit ist auf etwa **9,9 s** begrenzt: längere Notenwerte (zum Beispiel 8 Bars bei 120 BPM = 16 s) werden **stillschweigend auf diese Grenze geklemmt**. Kein Ping-Pong und kein Hochpass-Regler in Version 1. Die Liste ist Teil des gespeicherten Zustands (Index), siehe 7.3.
- Anpassung: Zufallsgenerator aus dem Preset-Seed ableiten.
- Matrix-Ziele: Time, Feedback, Wet/Dry, Filter (Tone), Mod Depth (Wow).

### 3.5 Reverb und Shimmer

- **Reverb:** FDN-Hall mit Size, Decay, Damping, Mix und **Freeze** (hält den Hall unendlich, **entschieden**). (FDN umgesetzt.)
  - **Freeze (Entschieden, abweichend vom Ursprungstext):** Im eingefrorenen Zustand wird der Dämpfungs-Tiefpass **abgeflacht** (Schleifenverstärkung 1, Fahne spektral flach), denn ein verlustbehafteter Tiefpass in einer Schleife mit Verstärkung 1 hält die Fahne nicht innerhalb von 1 dB über 30 s. Eine eingefrorene Fahne verliert dadurch ihre Dämpfungsfarbe. Beim Ausschalten klingt der Hall normal ab.
  - **Werkspresets laden immer mit Freeze aus (Entschieden):** Das Einfrieren ist eine Spielgeste (Schalter in der Performance-Ansicht). Ein Vorlauf der Engine, der den Hall schon beim Laden eingefroren aufbaut, ist nicht Teil von Version 1. *Frozen Horizon* und *Frozen Choir* haben lange Decay-Zeiten (≥ 25 s) und weisen in der Beschreibung darauf hin.
- **Shimmer: parallel zum Reverb (entschieden)**, mit eigenem Hallzweig und Pitch-Shift-Feedback. Parameter: Amount, Mix, Feedback, Pitch Shift (frei in Halbtönen, Standard +12, granular), Diffusion, Tone. **Amount** ist der Pegel des pitch-verschobenen Signals, das in das Feedback des Shimmer-Hallzweigs eingespeist wird; **Mix** ist der Nasspegel des Shimmer-Zweigs im Ausgang (Entschieden bei der Umsetzung, da die ursprüngliche Spezifikation beide ohne Definition nennt). Im Feedback des Shimmers regelt zusätzlich ein RMS-Regler den Pegel, weil `tanh` allein im 60-s-Test Spitzen von etwa 4,5 zuließ.
- In `dubgefahren` gibt es nur einen Spring-Reverb, der Hall und der Shimmer werden neu gebaut.

### 3.6 Output

- Pan, Width, Volume.
- **Limiter** immer am Ende: `dubgefahren/engine/Limiter.h` (Peak-Limiter, Decke −0,3 dBFS, 100 ms Release, stereo-verkoppelt; übernommen).
- Delay und Shimmer begrenzen ihr Feedback zusätzlich intern.

---

## 4. Modulation

### 4.1 Quellen

| Quelle | Stand | Festlegung |
|---|---|---|
| LFO 1 bis 4 | Entschieden | Siehe 4.2. |
| Drift | Annahme | **4 Instanzen**, langsamer Random Walk. Parameter: Rate, Range, Glättung. Wert bleibt in −1 bis +1 und klebt nicht an den Rändern. Eigener Zufallsstrom pro Instanz aus dem Preset-Seed. Als Matrix-Ziele gibt es nur **Rate und Range**; die Glättung (Smoothing) ist kein Ziel. |
| Random | Annahme | **2 Instanzen**, wahlweise Sample & Hold (gestuft) oder geglättet (Slew). Takt über Hz oder Tempo Sync, optional per MIDI-Note getriggert. |
| Envelope | Entschieden | **1 globale AHDSR**, legato (startet bei der ersten Note, triggert bei weiteren nicht neu), **kein Loop**. **Steuert fest den Pegel der Oszillatoren im Modus MIDI** und ist zusätzlich Matrix-Quelle. Läuft nur durch MIDI-Noten. Neu zu schreiben, die Envelope in `dubgefahren` kennt nur A und R. |
| MIDI | Teilweise offen | Note, Velocity, Release Velocity, Aftertouch, Mod Wheel, Pitch Bend, frei zuweisbare CCs. **CC-Slots (entschieden):** 8 frei zuweisbare CC-Slots als Matrix-Quellen (CC 1 bis 127 wählbar, Mod Wheel hat eine eigene Quelle) mit **MIDI-Learn** (Klick auf "Learn", der nächste eingehende CC wird übernommen). CC-Werte werden mit etwa 10 ms geglättet (Einschwingzeit: nach 10 ms über 95 % des Zielwerts, umgesetzt als Einpol mit τ = 2,5 ms). **Bedienung (gebaut):** Reiter **CC** im Modulationspanel der Edit-Ansicht, eine Zeile pro Slot mit der zugewiesenen Nummer (`MIDI 74`, frei: `---`), **LEARN** (währenddessen `WAITING` und **CANCEL**) und **CLEAR**. Nicht lernbar sind CC 0, CC 1 (Mod Wheel) sowie CC 120 und 123 (alle Noten aus). Es lernt höchstens ein Slot; ein bereits vergebener CC wandert in den lernenden Slot. Ein laufendes Learn endet ohne Zuweisung bei Preset-Wechsel, Laden eines Host-Zustands, `prepareToPlay` und beim Schließen des Editors. |

### 4.2 LFO

Jeder LFO hat: Shape, Rate, Sync, Depth, Phase und die drei Drift-Regler (4.3).

- **Wellenformen:** Sine, Triangle, Saw Up, Saw Down, Square, Random, Sample & Hold. (Der vorhandene `Lfo` in `dubgefahren` ist zu einfach und wird neu geschrieben. Nur die Seed-Ableitung wird wiederverwendet.)
- **Rate-Einheit:** Hz oder Tempo Sync, getrennte Auswahl. Hz von 0,001 bis 50 Hz (umgesetzt).
- **Tempo Sync und Matrix-Ziel "Rate" (Entschieden):** Bei eingeschaltetem Sync kommt die Rate allein aus Notenwert und Host-Tempo. Das Matrix-Ziel "LFO Rate" des betreffenden LFOs wird dann **ignoriert**; die Rate-Modulation wirkt nur im Hz-Modus.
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
- **Modulator auf Modulator** ist möglich. Daher gehören **LFO-Rate, -Depth und -Phase** (und Drift Rate und Range) zu den Zielen. Das war im ursprünglichen Konzept nicht enthalten.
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
| Modulatoren (neu) | LFO Rate, Depth, Phase; Drift Rate und Range (nicht Smoothing) |

**Wave Shape (entschieden):**
- Bei Sine, Triangle, Saw und Square überblendet der Wert stufenlos durch die Reihe Sine → Triangle → Saw → Square.
- Bei Noise steuert er die **Farbe** (Tiefpass über das Rauschen, von dunkel bis hell).
- Zusätzlich gibt es eine **feste Auswahl** der fünf Wellenformen (Sine, Triangle, Saw, Square, Noise), damit sie direkt anwählbar bleiben. Wave Shape verschiebt die Basis, die die Auswahl bestimmt.

**Ziel-Skalierung (Entschieden bei der Umsetzung):** Die Spezifikation nannte keine Zuordnung von Amount 1,0 zu einem Wert. Gebaut ist `targetRange(Target)` in `engine/ModIds.h`: Vollausschlag in der natürlichen Einheit des Ziels (Oktaven: Cutoff 5, Resonator-Frequenz 4, Delay-Zeit 2, LFO- und Drift-Rate 4; Halbtöne: Pitch 24, Shimmer-Pitch 12; Cent: Fine Tune 100; Bit: Bit-Tiefe 15; Samples: Crush-Rate 63; dB: Output-Volume 24; sonst 1,0). Der Verbraucher klemmt auf den Parameterbereich. Die Werte sind pro Ziel mit einer Zeile änderbar.

**Anzeige der Modulation (Entschieden, gebaut):** Pro Ziel meldet die Engine den modulierten Wert (73 Ziele, relaxed Atomics, am Blockende geschrieben, ohne Eingriff in das DSP). Der Regler zeigt **pro Ziel einen Streifen** von Einstellwert zu moduliertem Wert, solange das Ziel geroutet ist. Bei Tempo-Sync des Delays zeigt der Zeit-Regler keinen Streifen für die freie Zeit.

**Offen:** Glättung der Delay-Zeit-Modulation (das Gleiten im TapeDelay deckt das teilweise ab; im Hörtest zu prüfen).

---

## 5. Generatives Verhalten

- **Version 1:** Evolution entsteht durch **Modulation und Pitch-Drift**. Drift auf Pitch/Fine Tune lässt die Oszillatoren gegeneinander schweben.
- **Später (nicht Teil von Version 1):** Ein **Note-Generator** (Skalen, Wahrscheinlichkeit, Intervalle), der sich über Pitch und Fine Tune in die Matrix einhängen kann.
- **Start:** Ein Preset mit AUTO-Oszillatoren beginnt **sofort beim Laden und Abspielen**, ohne MIDI.
- **Seed (Entschieden, R20):** Jedes Preset speichert einen **festen Seed** für Drift, Random, Relative Randomness und das Delay-Rauschen. Die Engine **läuft frei** ab `prepareToPlay` bzw. ab dem Laden oder Wechseln eines Presets und wird **nicht** beim Transportstart neu gestartet (AUTO-Oszillatoren, Drift, LFOs ohne Host Lock, Random und Effektfahnen hängen davon ab, wie viele Samples seit dem Start verarbeitet wurden). Das Ergebnis ist daher **reproduzierbar ab dem Laden bzw. ab dem Preset-Wechsel mit demselben `prepare`**: Ein Offline-Bounce gleicht einem Echtzeit-Durchlauf nur dann, wenn beide direkt nach dem Laden (bzw. nach einem erneuten `prepare`) starten. Ob ein Host vor dem Export neu vorbereitet, hängt vom Host ab; ein Unterschied dort ist erwartetes Verhalten und kein Fehler des Seeds. Optional gibt es einen Schalter "zufälliger Seed beim Laden": Der neue Seed wird **beim Laden eines Presets** gezogen (`loadPreset`) und im Zustand gespeichert, **nicht**, wenn der Host eine Sitzung wiederherstellt (Projekt öffnen, Spur duplizieren, Undo): Dort bleibt der gespeicherte Seed.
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
- Preset-Wechsel: harter Wechsel mit kurzer Ausblendung, Rückfrage bei ungespeicherten Änderungen (wie `PresetBar` in dubcycling). **Umgesetzt (Entschieden):** Der Audiothread blendet über 50 ms mit den bisherigen Parametern aus, übernimmt am Nullpunkt den neuen Klang, startet die Engine neu (Seed, Zustand der Oszillatoren, Modulatoren und Effektfahnen; **gehaltene MIDI-Noten enden dabei und werden nicht wiederholt**) und blendet über 50 ms ein. Ein weiterer Wechsel während der Blende: der letzte gewinnt, aus dem Einblenden wird von der aktuellen Lautstärke aus ausgeblendet (kein Sprung). Ohne laufendes Audio gilt der Wechsel beim nächsten `prepareToPlay`. Das Wiederholen gehaltener Noten nach dem Neustart ist nicht Teil von Version 1.
- Umordnen der Effektblöcke per Drag-and-Drop, Änderung erst beim Loslassen (Vorbild `FxList` und `FxOrder` in dubcycling).
- Modulierte Regler zeigen den modulierten Wert live (heller Streifen auf dem Segmentregler). **Umgesetzt**, siehe 4.4: pro Ziel ein Streifen für alle 73 Ziele.
- Scopes pro LFO, Drift und Random. Bei sehr langsamen Quellen ein Positionspunkt statt eines Verlaufs. UI-Timer etwa 30 Hz, Werte aus dem Audiothread über Atomics. **Umgesetzt**; die Positionspunkt-Darstellung gilt im Modulationsstreifen der Performance-Ansicht ebenso.
- Reglerverhalten: Doppelklick für Standardwert und Mausrad **gebaut** (JUCE-Standard), Rate logarithmisch (im Sync-Modus Stufen). **Offen (Backlog):** Shift für feines Ziehen ist **nicht umgesetzt** (JUCEs Slider hat das nicht von selbst); im Host prüfen, ob es fehlt.
- Fenster skalierbar, Startgröße 1200 × 760, Grenzen **900 × 560 bis 1800 × 1400** (umgesetzt). Bei 900 × 560 überlappt nichts (per Test geprüft); wie es im Host aussieht, ist noch zu prüfen.
- Kein Undo/Redo in Version 1. **Tooltips (gebaut):** Der Editor besitzt ein `TooltipWindow` (Verzögerung 700 ms); jeder Parameterregler zeigt "Parametername: Wert" (derselbe Text wie im Wertefeld, auch auf dem Wertefeld selbst), dazu die Tooltips der Preset-Leiste, der Slots und der Effektliste.

**Oszillator-Anzeige (entschieden, gebaut):** Tonhöhe in Halbtönen und Cent mit Notenname (C3 usw., bezogen auf den globalen Root). Bei MIDI und BOTH zusätzlich die aktuell gespielte Note (Notenname). **Einschränkung:** Die MIDI-Note 0 wird in dieser Anzeige nicht dargestellt (der Wert 0 bedeutet "keine Note"). Auf AUTO-Oszillatoren erscheint keine gespielte Note.

**Regler-Beschriftung (Entschieden bei der Umsetzung):** Die Zahlenfelder der Regler zeigen Einheiten und sinnvolle Nachkommastellen (zentrale Zuordnung in `plugin/ui/ParamText.cpp`, Eingabe wird so gelesen, wie sie angezeigt wird, etwa Cent, Prozent, dB und Hz).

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

**Gebaute Performance-Ansicht (Entschieden, ersetzt "Offen: genaues Layout"):**
- Die drei Graphen sind Zellenraster mit einheitlicher Zelle: Raster 5 px, Zelle 4 px. Spektrum 90 Bänder (30 Hz bis 18 kHz, logarithmisch) × 24 Segmente; Spektrogramm 90 Spalten × 30 Zeilen über 60 s (6 Farbstufen; drei Bänder je Zeile); Vektorskop 36 × 36 Zellen mit einem Nachleuchten von etwa 0,3 s. Die Zellen wachsen nicht mit dem Fenster mit, das Raster ist an die Breite gebunden.
- **Modulationsstreifen:** 11 Kacheln (LFO 1 bis 4, Drift 1 bis 4, Random 1 und 2, Envelope). Der Streifen zeigt **nur Quellen, die in der Matrix als Quelle oder Amount-Modulator eines aktiven Slots geroutet sind**; langsame Quellen mit Positionspunkt statt Verlauf. Die MIDI-Quellen und CC-Slots haben keine Kachel.
- **Regler:** Output-Volume, Delay-Feedback, Reverb-Mix, Shimmer-Mix, Filter-Cutoff, Reverb-Freeze (Schalter), Oszillator-Modus pro Oszillator (AUTO / MIDI / BOTH) und Bypass der vier Effektblöcke, wie angenommen.
- Kein Zeichnen und kein FFT, wenn das Fenster nicht sichtbar oder die Edit-Ansicht offen ist. Nach einigen leeren Ticks (Host gestoppt oder Bypass) klingen die Anzeigen ab.
- **Polish-Schuld:** Bei 1200 × 760 bleibt zwischen Modulationsstreifen und Reglern etwa 150 px freie Fläche, und der Streifen der LFO-/Envelope-Scopes ist hoch. Vorschlag: `kStripMaxH` senken und die Regler unten verankern. Rein optisch, noch nicht behoben.

**Edit-Ansicht, wie gebaut:** Unter der Effektkette sitzt eine kleine **OUTPUT-Zeile** mit Pan, Width und Volume (im Effekt-Panel, `FxPanel.cpp`). Der Effektbereich wählt beim Start den ersten Block (Filter) vor. Der Filter-Typ ist ein Regler (stufenlos), kein Auswahlfeld.

### 7.2 Presets und NKS

**Bank-System (entschieden):** Das Bank-System aus `dubcycling/plugin/presets` (`BankStore`, `BankFormat`, `BankArchive`) wird übernommen und angepasst.

- **Umgesetzt (Entschieden):** `BankStore`, `BankFormat`, `BankArchive` (bank.json Version 1), Fingerabdruck, ZIP-Import und -Export; der Name "Factory" ist in jeder Schreibweise für die Werksbank reserviert, die Werksbank ist schreibgeschützt, Bankname und Ablage werden nur über die Liste der Bänke aufgelöst. Die PresetBar hat Bank, Preset, Kategorie- und Tag-Filter, Suche, Vor/Zurück, SAVE, SAVE AS, "New bank", Import, Export und die Rückfrage bei ungespeicherten Änderungen (verglichen werden alle Parameter inklusive der Amounts 1 bis 8, die Slots 9 bis 32, Gruppen, Reihenfolge, Bypass, Seed und Seed-Modus).
- **Bleibt:** Bankstruktur `<Root>/<Bank>/bank.json` mit mehreren Presets pro Bank, Versionierung (ältere Versionen werden gelesen und mit Standardwerten ergänzt, neuere abgelehnt), die Absicherung (portable Namen, Längen- und Tiefenlimits, Begrenzen der Zahlen, beschädigte Einträge überspringen, nie überschreiben), Zahlen mit bis zu 17 Stellen, `presetFingerprint` für "ungespeicherte Änderungen", ZIP-Import und -Export (atomar, gegen feindliche Archive abgesichert).
- **Fällt weg:** alles zu Samples (`samples/`, Pfade, `SampleMissing`, `SampleNameInvalid`) und alles Loop-, Regions-, Pass- und Rule-spezifische. Das ZIP enthält nur noch `bank.json`.
- **Neu:** Metadaten pro Preset (Kategorie, Tags, optional Autor und Beschreibung); Preset-Inhalt mit allen Parametern, Seed, Seed-Modus (fest oder zufällig beim Laden), Effektreihenfolge, den vier Gruppennamen und den 32 Slots der Matrix; Parameter-Reihenfolge für NKS (8er-Seiten) als vorbereitetes Metadatum.
- Ablage: `Dokumente/Dubgedrifted/Presets` (analog `BankStore::defaultRoot()`).
- **Kategorien** stehen in den Metadaten, nicht in Ordnern. Eine Bank enthält Presets aller Kategorien, der Browser filtert nach Kategorie und Tag.
- **Werkspresets** sind eine **eigene, schreibgeschützte Bank**, die mit dem Plugin installiert wird. Nutzer können Presets daraus in eine eigene Bank kopieren. Alle Nutzer-Presets liegen in eigenen Bänken.
- **Umfang zum Start:** etwa **20 bis 30** Werkspresets, mindestens 3 bis 4 pro Kategorie. **Gebaut: 24 Presets** in der Werksbank, erzeugt von `tools/make_factory_bank` aus `FactoryPresets.cpp` in `plugin/presets/factory/Factory.bank.json` (als Binärressource eingebettet). Alle laden mit Freeze aus (siehe 3.5). Die Namen für "Rhythmic Motion" wurden bei der Umsetzung gewählt (Vorschläge: Pulse Garden, Slow Ratchet, Tidal Loom, Clockwork Haze) und lassen sich umbenennen. Die Klangqualität der 24 Presets ist **Offen** (Hörtest).
- **Preset-Browser:** Basis ist die `PresetBar` aus dubcycling, ergänzt um Kategorie-Filter, Tag-Filter, Suche und Vor/Zurück-Tasten.

**Kategorien (fest):** Atmospheres, Drones, Dub Atmospheres, Shimmer Spaces, Rhythmic Motion, Experimental.

**Tags (frei vergebbar, Vorschlagsliste):** Ambient, Drone, Dub, Shimmer, Dark, Bright, Slow, Rhythmic, Experimental, Generative.

**Namen aus dem Konzept:** Frozen Horizon, Endless Fog, Arctic Sleep, Deep Reactor, Black Resonance, Echo Clouds, Dub Nebula, Feedback Rain, Crystal Bloom, Frozen Choir, Quantum Delay, Controlled Chaos. Für "Rhythmic Motion" wurden bei der Umsetzung Namen gewählt (siehe oben).

**NKS (entschieden): nicht Teil von Version 1.** Gründe: Lizenzbedingungen des NKS-SDK sind mit AGPL-3.0 noch zu prüfen, Komplete Kontrol und Maschine laufen nur unter Windows und macOS, es braucht Preview-Audio, Parameter-Seiten und Metadaten pro Preset. Vorbereitet werden die Metadaten (Kategorie, Tags, Parameter-Reihenfolge in 8er-Seiten), damit die Umstellung später ein Exportschritt ist.

### 7.3 Qualität und Projektsetup

**Entschieden:**
- **CPU-Ziel:** Eine Instanz bleibt unter etwa **10 % eines Kerns** bei 48 kHz und 256 Samples Puffer auf einem durchschnittlichen Rechner. Größte Posten sind Shimmer (Pitch Shifter) und FDN-Hall. **Messung (Entschieden):** Der Test `cpu budget` rendert 10 s Audio (4 Oszillatoren im BOTH-Modus, 4 gehaltene Noten, alle Effekte, 32 Slots) und verlangt unter 1 s Wanduhrzeit. Er läuft nur mit `DD_CPU_BUDGET=1` und nur im Release (lokal setzt `build.ps1 test` die Variable, in der CI nicht), plus ein eigener, nicht blockierender CI-Schritt mit bis zu drei Versuchen. Gemessen auf dem Entwicklungsrechner (Windows, Release): 0,67 s, also 6,7 % eines Kerns nur für die Engine. **Offen:** die Messung im Host mit CpuMeter am aufwändigsten Werkspreset.
- **CpuMeter** aus `dubcycling/plugin/ui/CpuMeter.*` wird übernommen und in die UI eingebaut (gebaut, in der Kopfzeile).
- **Releases wie in dubcycling:** GitHub-Release mit gepackten Artefakten für Windows, macOS und Linux (`.github/workflows/release.yml` bei `v*`-Tags: Build, Tests, Steinberg-Validator und pluginval Level 5, dann Packaging).
- **JUCE 8.0.15** (Pin von dubcycling) und Catch2 per `FetchContent`.

**Annahmen:**
- **Sample-Rates:** 44,1 bis 192 kHz. Alle Zeitkonstanten in Sekunden statt in Samples. Getestet bei 44,1, 48 und 96 kHz.
- **Latenz:** möglichst 0, dem Host wird keine gemeldet (der Shimmer arbeitet im Feedback eines Hallzweigs). (So umgesetzt.)
- **Projektstruktur:** wie dubcycling (`engine/`, `plugin/`, `tests/`, `tools/`, `docs/`, `build.ps1` mit `configure`, `build`, `test`, `validate`, `all`, `CMakePresets.json` für Windows, macOS, Linux).
- **CI:** `.github/workflows/build.yml` (Build, Tests, Steinberg-Validator und pluginval Stufe 5 bei jedem Push und Pull Request) und `release.yml` (dasselbe plus Paketieren und Veröffentlichen), beide auf allen drei Plattformen. Unter Linux laufen Validator und pluginval unter `xvfb-run`. **Ein Release ist alles oder nichts (Entschieden, R21):** der Job `publish` läuft nur, wenn alle drei Plattformen gebaut, getestet, validiert und verpackt wurden, und prüft, dass genau drei Archive vorliegen; ein gezieltes Teil-Release ist nicht vorgesehen (ein manueller Lauf erzeugt weiter die Archive als Workflow-Artefakte).
- **Gespeicherter Vertrag (Entschieden):** Die Ganzzahlen der Modulationsquellen (`Source`, 26 Werte) und -ziele (`Target`, 73 Werte) stehen in Host-Zuständen und Bänken; die Choice-Parameter (Wellenform, Modus, LFO-Form, Random-Modus und die 36 Sync-Stufen von LFO, Random und Delay) speichern ihren Listenindex. Alle diese Listen sind **nur anhängen**: nie einfügen, umordnen oder umbenennen. Neue Ziele und Quellen kommen vor `Count`. `static_assert`s in `engine/ModIds.h` und Tests mit wörtlichen Ganzzahlen (`tests/plugin/test_ModContract.cpp`) halten das fest. Der Schlüssel-Text statt der Zahl bleibt eine mögliche spätere Änderung mit Rückfall auf Ganzzahlen.
- **Tests:** Unit-Tests für die Engine-Bausteine (Filter, Delay, LFO, Matrix) und **Determinismus-Tests** (gleicher Seed liefert bit-genau dasselbe Audio, auch bei verschiedenen Puffergrößen).

**Offen:**
- Name und Branding (Prüfung von Marke und Domain liegt beim Projektinhaber).
- **Hörtests:** Pegel, Klang und Entwicklung der 24 Werkspresets; Aliasing des Saturators bei starkem Drive (siehe 3.3); Glättung der Delay-Zeit-Modulation; die Startwerte der drei Drift-Regler.
- **Host-Test:** Ableton Live (Laden, Preset-Wechsel, Automation, Speichern und Laden, Bounce-Vergleich, CPU im Host) und die SAVE-AS- und New-bank-Dialoge, die nur als Snapshots und per Test geprüft sind. Ablauf in `docs/host-test-checklist.md`.
- **macOS und Linux:** Nur in der CI gebaut, getestet und validiert; ein Host-Test auf diesen Plattformen steht aus. Die ARM-Seite (Speicherordnung zwischen Audio- und UI-Thread; der Prozessor setzt einen Acquire-Zaun zwischen dem Lesen der Parameter und der Preset-Anforderung; auf x86 nicht prüfbar; auf der Schreibseite ersetzt JUCEs seq_cst-Parameter-Store den Release-Zaun, siehe Kommentar an `beginPresetSwitch`; auf ARM ungetestet) ist ungetestet.
- **Tail-Länge (Entschieden):** `getTailLengthSeconds()` meldet **unendlich** (VST3: `kInfiniteTail`), weil Freeze den Hall unendlich hält und das Delay selbst oszillieren kann. Eine endliche Angabe ließe den Host klingende Fahnen abschneiden. Das Verhalten in Live steht noch aus (Checkliste, Abschnitt 5).
- **Reglerfeeling (Offen):** Shift-Feinziehen fehlt (siehe 7.1); das Gefühl des Pitchrads (±2 Halbtöne, Glättung 2,5 ms) und die Tooltips im Host prüfen.
- **Seed und Bounce (Offen, im Host zu klären):** ob Live vor dem Export neu vorbereitet (`prepare`); siehe 5 und Checkliste, Abschnitt 2.
- **NKS:** nicht Teil von Version 1, geplant für danach (Lizenzprüfung, Preview-Audio, Seiten aus dem Metadatum).

---

## 8. Abweichungen von der ursprünglichen Planung

Was beim Bauen anders wurde als im Ursprungstext (Details jeweils am Eintrag):

1. **Pulsbreite** (3.1) ist zurückgestellt: der Square hat fest 50 %.
2. **Freeze** (3.5) flacht den Dämpfungs-Tiefpass ab; die eingefrorene Fahne verliert ihre Dämpfungsfarbe.
3. **Werkspresets laden ohne Freeze** (3.5); Freeze ist eine Spielgeste, kein Ladezustand.
4. **Saturator** (3.3): "ADAA genügt" ist eine unbestätigte Annahme; 2fach-Oversampling bleibt als Option.
5. **Shimmer** (3.5): Amount und Mix sind definiert, und im Feedback begrenzt ein RMS-Regler zusätzlich.
6. **Tempo-synchrone LFOs** (4.2) ignorieren das Matrix-Ziel "Rate".
7. **Ziel-Skalierung** (4.4): `targetRange` legt die Vollausschläge fest (in der Ursprungsfassung nicht definiert).
8. **Modulations-Streifen** (4.4, 7.1): pro Ziel statt pro Regler-Gruppe, über eine Erweiterung des Engine-Meters.
9. **Performance-Ansicht** (7.1): Raster einheitlich 5/4 px, Streifen nur mit gerouteten Quellen (11 Kacheln), Polish-Schuld bei 1200 × 760.
10. **Edit-Ansicht** (7.1): OUTPUT-Zeile; Fenstergrenzen 900 × 560 bis 1800 × 1400; Zahlenfelder mit Einheiten.
11. **Preset-Wechsel** (7.1): Ausblenden und Einblenden je 50 ms, die Engine startet neu und gehaltene MIDI-Noten enden.
12. **Gespielte Note** (7.1): MIDI-Note 0 wird in der Oszillator-Anzeige nicht gezeigt.
13. **Rhythmic-Motion-Namen** (7.2): bei der Umsetzung gewählt.
14. **CPU-Test** (7.3): mit `DD_CPU_BUDGET=1` geschaltet, in der CI nur informativ.
15. **Delay-Sync** (3.4): alle 36 Stufen statt 13; Zeiten über etwa 9,9 s werden geklemmt.
16. **Effektreihenfolge umschalten** (3): Ducking 2 × 40 ms statt Crossfade.
17. **Drift-Ziele** (4.4): nur Rate und Range, nicht Smoothing.
18. **Seed** (5): reproduzierbar ab Laden oder Preset-Wechsel, kein Neustart beim Transportstart; ein Bounce gleicht dem Echtzeit-Durchlauf nur bei gleichem Start nach `prepare`. Der Zufalls-Seed wird nur beim Laden eines Presets gezogen.
19. **Pitch Bend** (2): fest ±2 Halbtöne auf MIDI/BOTH, AUTO nicht, zusätzlich Matrix-Quelle.
20. **Regler** (7.1): Shift-Feinziehen nicht umgesetzt (Offen, Backlog); Tooltips gebaut.
21. **Tail-Länge** (7): `getTailLengthSeconds` ist unendlich (bis v0.1.0: 0).
