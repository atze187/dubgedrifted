# Dubgedrifted Version 1 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ein VST3-Instrument (Windows, macOS, Linux) mit vier paraphon gespielten Oszillatoren, einer Modulationsmatrix mit 32 Slots, vier frei anordenbaren Effektblöcken, Bank-basierten Presets sowie Edit- und Performance-Ansicht.

**Architecture:** `engine/` ist reines C++20 ohne JUCE-GUI und enthält alle DSP-Bausteine und die Modulation. Er wird von Catch2-Tests ohne Plugin-Host geprüft. `plugin/` enthält Parameter, Zustand, Presets, Processor und Editor und hängt an JUCE. Alles Zufällige leitet sich aus einem Preset-Seed ab (`Rng::derive`), damit gleicher Seed und gleiche Eingabe bit-genau gleiches Audio ergeben.

**Tech Stack:** C++20, JUCE 8.0.15 und Catch2 v3.16.0 per `FetchContent`, CMake >= 3.25, Ninja (macOS, Linux), PowerShell-`build.ps1` (Windows).

**Spec:** `docs/spec.md` (Abschnittsnummern unten beziehen sich darauf). Vorlagen im Schwesterprojekt `E:\Repos\dubcycling` (Gerüst, Presets, UI-Look) und `E:\Repos\dubgefahren` (TapeDelay, SvFilter, Saturator, Limiter, Oscillator).

## Global Constraints

- Namespace `dd`, Zielnamen `dd_engine`, `dd_plugin_shared`, `dd_tests`, Plugin-Name `Dubgedrifted`. Kommentare und Spezifikation deutsch, Bezeichner englisch.
- Lizenz AGPL-3.0 (`LICENSE` von dubcycling kopieren).
- Format: nur VST3, Windows, macOS (arm64 + x86_64, Deployment Target 11.0), Linux. Kein AU, CLAP, AAX.
- JUCE `8.0.15`, Catch2 `v3.16.0`, `CMAKE_CXX_STANDARD 20`, MSVC mit `/W4 /permissive- /utf-8`.
- Paraphon, genau 4 Oszillatoren. Matrix: genau 32 Slots, 4 Gruppen à 8, Amount −1 bis +1, Auswertung im Kontrollraster von 16 Samples.
- Kein Heap-Zugriff, kein Lock und keine Dateizugriffe im Audiothread. Keine Latenzmeldung an den Host.
- Keine globalen Zufallsquellen: jeder Zufall kommt aus `Rng`, abgeleitet vom Preset-Seed.
- Sample-Rates 44,1 bis 192 kHz, alle Zeitkonstanten in Sekunden. Tests laufen bei 44,1, 48 und 96 kHz.
- CPU-Ziel: unter etwa 10 % eines Kerns bei 48 kHz, 256 Samples.
- VST3-Validierung gemäß `~/.claude/CLAUDE.md`: `tools/vst3validator`, `build.ps1 validate` (Steinberg-Validator und pluginval Level 5), CI-Schritte auf jeder Plattform vor dem Packaging. Linux: `libgtk-3-dev libgtkmm-3.0-dev`, Validator und pluginval unter `xvfb-run`.
- Testbefehl (Windows): `powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1 test`. Einzelner Test: `build\tests\Release\dd_tests.exe "<Testname>"`.

## Review Focus

1. **Notensturm:** mehr Noten als freie Oszillatoren, doppelte Note, Note-Off einer gestohlenen Note, All-Notes-Off. Erwartung: keine hängende Note, kein Absturz (Task 4).
2. **Host ohne Transportinfo oder mit Tempo 0:** Host-Lock-LFOs fallen auf freilaufend zurück, kein NaN (Task 6).
3. **Puffergröße und Sample-Rate wechseln, `prepare` mehrfach:** gleiches Audio für gleichen Seed bei Puffern von 1 bis 4096 Samples (Task 17).
4. **Rückkopplung bis zum Anschlag** (Delay 110 %, Shimmer-Feedback, Resonator): Ausgang bleibt endlich und unter −0,3 dBFS, kein NaN, kein Dauerbrummen nach Stille (Tasks 13, 15, 16).
5. **Preset-Dateien aus fremder Hand:** zu neue Version, abgeschnittenes JSON, Zahlen außerhalb des Bereichs, Namen wie `con`: es wird nichts überschrieben, nichts geladen, die Meldung ist lesbar (Task 19).
6. **Effektreihenfolge während des Spielens umstellen:** kein Knacken, Delay- und Hallfahne laufen weiter (Task 16).
7. **Alle vier Oszillatoren AUTO, keine MIDI-Note:** Klang beginnt sofort nach `prepare` (Task 17).

---

## Phase 1: Gerüst

### Task 1: Build-Gerüst und Smoke-Test

**Files:**
- Create: `CMakeLists.txt`, `CMakePresets.json`, `build.ps1`, `.gitignore`, `.gitattributes`, `LICENSE`, `engine/CMakeLists.txt`, `engine/Version.h`, `engine/Version.cpp`, `tests/CMakeLists.txt`, `tests/test_Smoke.cpp`
- Vorlage: gleichnamige Dateien in `E:\Repos\dubcycling` (Projektname, Präfix `dc` → `dd`, Version `0.1.0`).

**Interfaces:**
- Produces: CMake-Ziele `dd_engine` (STATIC, `target_include_directories(PUBLIC ${PROJECT_SOURCE_DIR})`) und `dd_tests`; `build.ps1` mit `configure|build|test|validate|all`; `dd::versionString() -> const char*`.

- [ ] **Step 1: Test schreiben** in `tests/test_Smoke.cpp`: `TEST_CASE("version string is not empty")` mit `REQUIRE(std::string(dd::versionString()) == "0.1.0")`.
- [ ] **Step 2: Gerüst anlegen** (Dateien aus der Vorlage, `.gitattributes` mit `* text=auto eol=lf` und `*.ps1 text eol=crlf`). Test muss fehlschlagen, solange `Version.cpp` fehlt: `build.ps1 configure; build.ps1 build` → Linkfehler.
- [ ] **Step 3: `dd::versionString()` implementieren** in `engine/Version.cpp`.
- [ ] **Step 4: `build.ps1 test`** → 1 Test grün.
- [ ] **Step 5: Commit** `build: add CMake scaffold with engine library and Catch2 smoke test`.

### Task 2: Leere Plugin-Hülle, Validator und pluginval

**Files:**
- Create: `plugin/CMakeLists.txt`, `plugin/DubgedriftedProcessor.h/.cpp`, `plugin/ui/Editor.h/.cpp` (leeres Fenster 1200 × 760, skalierbar), `tools/vst3validator/CMakeLists.txt`, `tools/vst3validator/CMakePresets.json`
- Modify: `CMakeLists.txt` (`add_subdirectory(plugin)`), `build.ps1` (`validate`), `.gitignore` (`tools/bin/`)
- Vorlage: `E:\Repos\dubcycling\plugin\CMakeLists.txt` und `tools\vst3validator`.

**Interfaces:**
- Produces: VST3-Ziel `Dubgedrifted` (Instrument, MIDI-Eingang, Stereo-Ausgang, `NEEDS_MIDI_INPUT TRUE`, `IS_SYNTH TRUE`); `dd_plugin_shared` (STATIC, später Presets und Zustand).

- [ ] **Step 1:** Plugin bauen: `build.ps1 build` → `Dubgedrifted.vst3` entsteht.
- [ ] **Step 2:** `build.ps1 validate` ausführen. Erwartet: Steinberg-Validator und pluginval (Level 5, Datei `tools/bin/pluginval.exe` wie in dubcycling) melden 0 Fehler.
- [ ] **Step 3:** Commit `plugin: add empty VST3 shell with validator tooling`.

### Task 3: CI-Workflows

**Files:**
- Create: `.github/workflows/build.yml`, `.github/workflows/release.yml`
- Vorlage: die gleichnamigen Dateien in `E:\Repos\dubcycling\.github\workflows`.

- [ ] **Step 1:** `build.yml`: Build, Tests und Upload der `.vst3` bei jedem Push und Pull Request auf windows-latest, macos-latest und ubuntu-latest.
- [ ] **Step 2:** `release.yml` bei `v*`-Tags: Build, Tests, Steinberg-Validator und pluginval Level 5 **vor** dem Packaging, danach GitHub-Release mit Artefakten aller drei Plattformen. Linux-Schritte unter `xvfb-run`, Pakete `libgtk-3-dev libgtkmm-3.0-dev`.
- [ ] **Step 3:** YAML prüfen (`actionlint`, falls installiert, sonst Sichtprüfung gegen die Vorlage). Ein Lauf auf GitHub ist erst nach dem Anlegen des Remotes möglich und wird dann nachgeholt.
- [ ] **Step 4:** Commit `ci: add build and release workflows for all platforms`.

---

## Phase 2: Engine-Kern

### Task 4: Rng, Oszillator, Mixer, Stimmenvergabe

**Files:**
- Create: `engine/DspMath.h` (aus `dubgefahren/engine/DspMath.h` übernehmen), `engine/Rng.h`, `engine/Oscillator.h/.cpp`, `engine/Mixer.h`, `engine/VoiceAllocator.h/.cpp`, `tests/test_Oscillator.cpp`, `tests/test_VoiceAllocator.cpp`, `tests/test_Rng.cpp`

**Interfaces:**
- Produces: 
  - `struct Rng { explicit Rng(std::uint32_t seed); float next01(); float nextBipolar(); static std::uint32_t derive(std::uint32_t presetSeed, std::uint32_t stream); };` (Ableitung wie `Lfo::reset` in dubgefahren)
  - `enum class Waveform { Sine, Triangle, Saw, Square, Noise };` `struct Stereo { float l, r; };`
  - `class Oscillator { void prepare(double sampleRate, std::uint32_t seed); void setPhaseOffset(float radians); /* geklemmt auf 0..2,094 (120°) */ Stereo process(Waveform base, float shape /*0..1*/, float freqHz); };` Phase als `double`. Shape überblendet Sine → Triangle → Saw → Square; bei `Noise` ist Shape die Farbe (Tiefpass, 0 = dunkel).
  - `enum class OscMode { Auto, Midi, Both };`
  - `class VoiceAllocator { void setModes(const std::array<OscMode,4>&); struct NoteOnResult { int osc; int stolenNote; /* -1 wenn nichts gestohlen */ }; NoteOnResult noteOn(int note); int noteOff(int note); /* Oszillator-Index oder -1 */ void allNotesOff(); int noteFor(int osc) const; /* -1 wenn keine */ bool anyHeld() const; int lastNote() const; };`
  - `struct MixerChannel { float level; float pan; bool mute; };` `Stereo mixChannels(const std::array<Stereo,4>&, const std::array<MixerChannel,4>&)` (Pan: Equal-Power).

- [ ] **Step 1: Tests schreiben:**
  - `"allocator takes first free midi-capable oscillator"`: Modi {Auto, Auto, Both, Midi}: `noteOn(60).osc == 2`, `noteOn(64).osc == 3`.
  - `"allocator steals the oldest note when full"`: dritte Note → `stolenNote == 60`, `osc == 2`; `noteOff(60)` danach gibt `-1`.
  - `"all auto means no note is ever allocated"`: `noteOn(60).osc == -1`.
  - `"same note twice does not occupy two oscillators"`.
  - `"allNotesOff clears everything"`: `anyHeld() == false`.
  - `"oscillator is deterministic for equal seed"`: zwei Instanzen, 4096 Samples Noise, bitgleich; anderer Seed → verschieden.
  - `"phase offset is limited to 120 degrees"`: `setPhaseOffset(6.0f)` verhält sich wie 2,094.
  - `"saw has no energy above nyquist alias floor"`: Saw 5 kHz bei 48 kHz, Spektrum: höchster Alias-Peak mindestens 40 dB unter der Grundwelle (PolyBLEP).
  - `"shape sweep is continuous"`: Differenz zweier Ausgaben bei Shape 0,500 und 0,501 unter 0,01 RMS.
  - `"derive gives different streams"`: `derive(1,0) != derive(1,1)`.
- [ ] **Step 2:** Tests ausführen → kompilieren nicht (Header fehlen).
- [ ] **Step 3: Implementieren.** Oszillator auf Basis von `dubgefahren/engine/Oscillator.cpp` (PolyBLEP), plus Noise, Shape-Überblendung, Phasen-`double`, Phasenversatz für den rechten Kanal. Allocator wie in Spec Abschnitt 2 (erster freier MIDI/BOTH-Oszillator, bei Überlauf älteste Note stehlen).
- [ ] **Step 4:** `build.ps1 test` → alle neuen Tests grün.
- [ ] **Step 5:** Commit `engine: add oscillator, mixer and paraphonic voice allocator`.

### Task 5: AHDSR-Envelope

**Files:** Create `engine/Envelope.h/.cpp`, `tests/test_Envelope.cpp`.

**Interfaces:**
- Produces: `struct EnvParams { float attack, hold, decay, sustain, release; /* Sekunden bzw. 0..1 */ }; class Envelope { void prepare(double sr); void setParams(const EnvParams&); void gateOn(); void gateOff(); void kill(); /* 5 ms */ float process(); bool active() const; };` Legato: `gateOn` bei laufender Hüllkurve startet **nicht** neu, `gateOff` erst, wenn der Aufrufer es nach der letzten Note meldet (die Logik dafür liegt in Task 17).

- [ ] **Step 1: Tests:** `"attack reaches 1.0 after attack time"` (±1 Sample), `"hold keeps level for hold time"`, `"decay settles on sustain"`, `"release returns to 0 and becomes inactive"`, `"gateOn while active does not restart"`, `"kill ends within 5 ms"`, `"zero times do not divide by zero"` (alle Zeiten 0, Ausgabe endlich).
- [ ] **Step 2:** Fehlschlag, **Step 3:** implementieren (linear oder exponentiell, nur eine Variante, in der Spec nicht festgelegt: linear), **Step 4:** Tests grün, **Step 5:** Commit `engine: add AHDSR envelope`.

### Task 6: LFO mit Sync, Host Lock und Retrigger

**Files:** Create `engine/Sync.h/.cpp`, `engine/Lfo.h/.cpp`, `tests/test_Sync.cpp`, `tests/test_Lfo.cpp`.

**Interfaces:**
- Produces:
  - `struct SyncDivision { int index; };` mit `double syncSeconds(SyncDivision d, double bpm)`; Stufen von 1/32 bis 64 Takte, je normal, punktiert, Triole; `int syncDivisionCount()`; `const char* syncDivisionName(int)`.
  - `enum class LfoShape { Sine, Triangle, SawUp, SawDown, Square, Random, SampleHold };`
  - `struct LfoParams { LfoShape shape; float rateHz; bool tempoSync; SyncDivision division; float depth; float phase; /* 0..1 */ bool retrigger; bool hostLock; float rateDrift, depthDrift, shapeDrift; /* 0..1 */ };`
  - `struct HostTime { bool valid; double bpm; double ppqPosition; double seconds; };`
  - `class Lfo { void prepare(double sr, std::uint32_t seed); void setParams(const LfoParams&); void retrigger(); float process(const HostTime&); /* −1..+1 */ };`
  - Bereich der freien Rate: 0,001 Hz bis 50 Hz.

- [ ] **Step 1: Tests:**
  - `"sync 1/4 at 120 bpm is 0.5 seconds"`, `"sync 64 bars at 120 bpm is 128 seconds"`, `"dotted is 1.5 times, triplet is 2/3"`.
  - `"sine completes one cycle in 1/rate seconds"` (±0,5 %).
  - `"host lock follows ppq position"`: nach Sprung auf neue ppq-Position erreicht die Phase den Zielwert innerhalb von 500 ms (Gleiten), nie ein Sprung größer als 0,05 pro Sample.
  - `"invalid host time falls back to free running"`: `HostTime{false}` mit `hostLock` → kein NaN, Verlauf stetig. **(Review Focus 2)**
  - `"bpm zero does not produce nan"`.
  - `"retrigger resets phase on request, free LFO does not"`.
  - `"relative randomness zero equals plain shape"`: alle drei Drifts 0 → Ausgabe identisch zu Referenz.
  - `"rate drift stays within one octave"`: bei 100 % effektive Rate in 0,5 × bis 2 × der eingestellten über 10 Minuten simulierte Zeit.
  - `"depth drift never exceeds the set depth and stays above half of it"`.
  - `"shape drift keeps the shape recognizable"`: Sine bei 100 % Shape Drift korreliert über einen Zyklus mit Sine oder Triangle mit |r| > 0,9, nie mit Square.
  - `"random and sample&hold ignore shape drift"`.
  - `"equal seed gives equal output, different seed differs"`.
- [ ] **Step 2:** fehlschlagen, **Step 3:** implementieren. Drift-Kanäle sind 3-Pol-gefilterte Zufallswerte wie in `dubgefahren/engine/TapeDelay.cpp` (`cascade3`, `randomWalkGain`), eigener `Rng`-Strom pro LFO und Kanal. Phasen-Gleiten bei Host-Lock-Sprung über ca. 300 ms. **Step 4:** grün, **Step 5:** Commit `engine: add LFO with tempo sync, host lock and relative randomness`.

### Task 7: Drift und Random als Quellen

**Files:** Create `engine/Drift.h/.cpp`, `engine/RandomSource.h/.cpp`, `tests/test_Drift.cpp`, `tests/test_RandomSource.cpp`.

**Interfaces:**
- Produces: `class Drift { void prepare(double sr, std::uint32_t seed); void setParams(float rateHz, float range, float smoothing); float process(); /* −range..+range */ };` `class RandomSource { void prepare(double sr, std::uint32_t seed); void setParams(bool slew, float rateHz, bool tempoSync, SyncDivision div, float slewTime); void trigger(); float process(double bpm); /* −1..+1 */ };`

- [ ] **Step 1: Tests:** `"drift stays inside its range over one hour simulated"`; `"drift does not stick to the edges"` (Anteil der Zeit mit |Wert| > 0,95 × Range unter 10 %); `"drift is smooth"` (größte Änderung pro Sample unter 1e-3 bei 0,1 Hz); `"sample and hold holds between clock ticks"`; `"slew never jumps"`; `"trigger forces a new value"`; `"same seed same output"`.
- [ ] **Step 2 bis 5:** wie üblich. Commit `engine: add drift and random sources`.

### Task 8: Modulationsmatrix

**Files:** Create `engine/ModIds.h`, `engine/ModMatrix.h/.cpp`, `tests/test_ModMatrix.cpp`.

**Interfaces:**
- Produces:
  - `enum class Source : int { None, Lfo1..Lfo4, Drift1..Drift4, Random1, Random2, Envelope, Note, Velocity, ReleaseVelocity, Aftertouch, ModWheel, PitchBend, Cc1..Cc8, Count };`
  - `enum class Target : int { ... }` für alle Ziele aus Spec 4.4 (Oszillatoren je Oszillator 1 bis 4: Pitch, FineTune, Level, Pan, StereoWidth, WaveShape; Filter: Cutoff, Resonance, Drive, Mix; Texture: SaturationAmount, ResonatorFrequency, ResonatorFeedback, BitDepth, CrushRate, CrushMix, Mix; Delay: Time, Feedback, WetDry, Filter, ModDepth; Reverb: Size, Decay, Damping, Mix; Shimmer: Amount, Mix, Feedback, PitchShift, Diffusion, Tone; Output: Pan, Width, Volume; Modulatoren: je LFO Rate, Depth, Phase und je Drift Rate, Range) plus `Count`; `const char* targetName(Target)`; `int targetGroup(Target)`.
  - `struct ModSlot { bool on = false; Source source = Source::None; Target target = Target::Count; float amount = 0; Source amountMod = Source::None; bool bipolarSource = false; };`
  - `constexpr int kNumSlots = 32, kSlotsPerGroup = 8;`
  - `using SourceValues = std::array<float, (int)Source::Count>;` `using TargetValues = std::array<float, (int)Target::Count>;`
  - `class ModMatrix { void setSlot(int i, const ModSlot&); const ModSlot& slot(int) const; void setGroupEnabled(int group, bool); void evaluate(const SourceValues&, TargetValues& out) const; };` Summiert pro Ziel (nicht geklemmt, das macht der Verbraucher).
  - Unipolare Quelle: Wert 0..1 wird auf 0..1 genommen, bipolare Quelle auf −1..+1 abgebildet (`2 * v − 1`).
  - Amount-Modulation: `effectiveAmount = amount * clamp(amountModValue, 0, 1)` mit der Quelle als unipolarem Wert 0..1 (ohne Amount-Mod-Quelle gilt Faktor 1).

- [ ] **Step 1: Tests:** `"empty matrix leaves all targets at zero"`; `"one slot adds source times amount"`; `"two slots on one target sum"`; `"amount of -1 inverts"`; `"disabled slot and disabled group contribute nothing"`; `"amount mod scales the routing"` (Mod Wheel 0 → Wirkung 0, 0,5 → halber Amount, 1 → voller Amount); `"bipolar flag maps unipolar source to -1..1"`; `"modulator targets are reachable"` (LFO1 Rate wird von Drift1 beeinflusst, Wert kommt unverändert in `out`); `"no slot touches memory outside arrays when target is Count"`; `"all 32 slots are evaluated"`.
- [ ] **Step 2 bis 5:** Commit `engine: add modulation matrix with 32 slots`.

### Task 9: MIDI-Quellen, CC-Slots und Learn

**Files:** Create `engine/MidiSources.h/.cpp`, `tests/test_MidiSources.cpp`.

**Interfaces:**
- Produces: `class MidiSources { void prepare(double sr); void setCcAssignment(int slot, int cc); /* 1..127, 0 = frei */ void startLearn(int slot); bool isLearning(int slot) const; void onCc(int cc, float value01); void onNoteOn(int note, float velocity01); void onNoteOff(int note, float releaseVelocity01); void onPitchBend(float v); /* −1..+1 */ void onAftertouch(float v); void process(int numSamples); /* Glättung ca. 10 ms */ void fill(SourceValues&) const; };` Mod Wheel (CC 1) und Velocity gelten global mit Wert der zuletzt gespielten Note; CC 1 belegt keinen CC-Slot.

- [ ] **Step 1: Tests:** `"learn takes the next cc and ends learning"`; `"cc 1 feeds mod wheel not a cc slot"`; `"values are smoothed over about 10 ms"` (nach 480 Samples bei 48 kHz über 95 % des Zielwerts, nach 10 Samples unter 50 %); `"velocity is the value of the last note on"`; `"unassigned cc is ignored"`; `"learn of an already used cc moves the assignment"`.
- [ ] **Step 2 bis 5:** Commit `engine: add midi sources with cc slots and learn`.

---

## Phase 3: Effekte

### Task 10: Filter

**Files:** Create `engine/fx/SvFilter.h/.cpp`, `engine/fx/FilterBlock.h/.cpp`, `tests/test_Filter.cpp`. Vorlage: `dubgefahren/engine/SvFilter.*`.

**Interfaces:**
- Produces: `class FilterBlock { void prepare(double sr); void setParams(float cutoffHz, float resonance, float type /*0..1*/, float drive, float mix); void process(float* l, float* r, int n); void reset(); };` Der Typ-Regler läuft stufenlos über LP (0), BP (1/3), HP (2/3) und Notch (1); Notch = LP + HP aus demselben SVF. Parameteraktualisierung im Kontrollraster (Koeffizienten alle 16 Samples interpoliert).

- [ ] **Step 1: Tests:** `"lowpass attenuates 10 kHz by at least 20 dB at 1 kHz cutoff"`; `"highpass attenuates 100 Hz by at least 20 dB at 1 kHz cutoff"`; `"notch removes the cutoff frequency by at least 30 dB"`; `"bandpass has peak gain 1 at cutoff"`; `"mix 0 is bit-identical to the input"`; `"drive adds harmonics only above 0"`; `"resonance max does not blow up"` (Impuls, nach 1 s Ausgang endlich und < 100); `"cutoff sweep produces no discontinuity above -60 dBFS"`.
- [ ] **Step 2 bis 5:** Commit `engine: add state variable filter block with notch`.

### Task 11: Texture (Saturation, Resonator, Bitcrush)

**Files:** Create `engine/fx/Saturator.h/.cpp` (aus dubgefahren), `engine/fx/Resonator.h/.cpp`, `engine/fx/Bitcrush.h/.cpp` (Basis dubcycling), `engine/fx/TextureBlock.h/.cpp`, `tests/test_Texture.cpp`.

**Interfaces:**
- Produces: `class TextureBlock { void prepare(double sr); void setParams(float satAmount, float resFreqHz, float resFeedback, float bitDepth /*1..16*/, float crushRate /*1..64, Bruchteile erlaubt*/, float crushMix, float mix); void process(float* l, float* r, int n); void reset(); };` Reihenfolge innen: Saturation → Resonator → Bitcrush. Saturator zweimal (L/R). Resonator: Comb-Filter, Feedback geklemmt auf 0..0,98. Bitcrush: Haltezeit als Bruchteil per Phasenakkumulator, Bit-Tiefe interpoliert.

- [ ] **Step 1: Tests:** `"saturator at drive 0 is bit-exact"`; `"saturator output is DC free for symmetric input"`; `"saturator aliasing below -50 dB for 8 kHz sine at drive 1"` (ADAA); `"resonator peaks at the set frequency"` (±5 %); `"resonator feedback 0.98 decays"` (nach 20 s Stille unter −80 dBFS); `"bitcrush at 16 bits and rate 1 is nearly transparent"` (< −90 dB Differenz); `"bitcrush silence stays exactly zero"`; `"fractional crush rate changes smoothly"` (Rate 3,0 → 3,1: kein Sprung im Ausgangsspektrum über −40 dB relativ); `"texture mix 0 is bit-identical"`.
- [ ] **Step 2 bis 5:** Commit `engine: add texture block with saturation, resonator and bitcrush`.

### Task 12: Dub Delay

**Files:** Create `engine/fx/TapeDelay.h/.cpp` (Basis `dubgefahren/engine/TapeDelay.*`), `engine/fx/DelayBlock.h/.cpp`, `tests/test_Delay.cpp`.

**Interfaces:**
- Produces: `class DelayBlock { void prepare(double sr, std::uint32_t seed); void setParams(float timeSeconds, bool sync, SyncDivision div, double bpm, float feedback /*0..1.1*/, float toneHz01, float wow, float wetDry); void process(float* l, float* r, int n); void reset(); };` Änderung gegenüber dem Vorbild: `rng_` wird in `prepare` aus `Rng::derive(seed, …)` gesetzt und in `reset()` wieder auf diesen Anfangswert; Sync-Notenwerte aus `syncSeconds`, aber begrenzt auf die maximale Delay-Zeit 10 s.

- [ ] **Step 1: Tests:** `"impulse echoes at the set time"` (±1 Sample bei 48 kHz, Wow 0); `"feedback 1.1 stays bounded for 60 s"` (Spitze < 4,0, kein NaN) **(Review Focus 4)**; `"equal seed gives bit-identical output, reset restores it"`; `"time change glides, no click"` (Zeit 0,2 → 0,4 s: größter Sprung zwischen zwei Samples < 0,1 bei Sinus 220 Hz); `"sync 1/4 at 120 bpm gives 0.5 s"`; `"wetDry 0 is bit-identical to input"`; `"tempo 0 does not crash"`.
- [ ] **Step 2 bis 5:** Commit `engine: port tape delay with preset seed and tempo sync`.

### Task 13: Reverb mit Freeze und Shimmer

**Files:** Create `engine/fx/FdnReverb.h/.cpp`, `engine/fx/PitchShifter.h/.cpp`, `engine/fx/ShimmerReverb.h/.cpp`, `engine/fx/SpaceBlock.h/.cpp`, `tests/test_Reverb.cpp`, `tests/test_Shimmer.cpp`.

**Interfaces:**
- Produces: 
  - `class FdnReverb { void prepare(double sr, std::uint32_t seed); void setParams(float size, float decay, float damping, float mix); void setFreeze(bool); void process(float* l, float* r, int n); void reset(); };` 8-Linien-FDN mit Hadamard-Matrix, Freeze = Feedback 1,0 ohne Eingang, Dämpfung bleibt aktiv; FdnReverb liefert nur das Wet-Signal und `mix` skaliert dieses.
  - `class PitchShifter { void prepare(double sr, std::uint32_t seed); void setSemitones(float); void process(const float* in, float* out, int n); };` granular, zwei Fenster mit Überblendung, keine Latenzmeldung.
  - `class ShimmerReverb { void prepare(double sr, std::uint32_t seed); void setParams(float amount, float mix, float feedback /*0..0.95*/, float semitones, float diffusion, float toneHz); void process(float* l, float* r, int n); void reset(); };` Eigener Hallzweig mit Pitch Shifter im Feedback.
  - `class SpaceBlock { /* parallel: Eingang → FdnReverb + ShimmerReverb, Summe + Dry */ void setReverb(...); void setShimmer(...); void setFreeze(bool); void process(float* l, float* r, int n); };`

- [ ] **Step 1: Tests:** `"reverb tail decays to below -60 dB after decay time"` (Faktor 2 Toleranz); `"freeze holds level within 1 dB for 30 s"`; `"freeze release decays again"`; `"damping reduces high frequency energy of the tail"`; `"reverb output is bounded for noise input"` (kein NaN, Spitze < 4); `"pitch shifter +12 doubles the frequency"` (Sinus 440 Hz → Spitze bei 880 Hz ±2 %); `"pitch shifter 0 semitones is nearly transparent"` (Korrelation > 0,95); `"shimmer feedback 0.95 stays bounded for 60 s"` **(Review Focus 4)**; `"shimmer amount 0 and mix 0 equals pure reverb"`; `"equal seed equal output"`; `"parallel block with both mixes 0 is bit-identical to input"`.
- [ ] **Step 2 bis 5:** Commit `engine: add FDN reverb with freeze, shimmer and parallel space block`.

### Task 14: Effektkette (Reihenfolge, Bypass, Output, Limiter)

**Files:** Create `engine/fx/Limiter.h` (aus dubgefahren), `engine/fx/OutputStage.h/.cpp`, `engine/fx/FxChain.h/.cpp`, `tests/test_FxChain.cpp`.

**Interfaces:**
- Produces: 
  - `enum class FxBlock { Filter, Texture, Delay, Space };` `using FxOrder = std::array<FxBlock,4>;` `constexpr FxOrder defaultFxOrder() = {Filter, Texture, Delay, Space}`; `bool isValidFxOrder(const FxOrder&)` (Permutation); ungültig → Standard.
  - `class OutputStage { void prepare(double sr); void setParams(float pan, float width, float volume); void process(float* l, float* r, int n); };` Width als Mid/Side.
  - `class FxChain { void prepare(double sr, std::uint32_t seed); FilterBlock& filter(); TextureBlock& texture(); DelayBlock& delay(); SpaceBlock& space(); OutputStage& output(); void setOrder(const FxOrder&); /* Crossfade 80 ms */ void setBypass(FxBlock, bool); void process(float* l, float* r, int n); };` Limiter immer als letzte Stufe, Decke −0,3 dBFS.

- [ ] **Step 1: Tests:** `"default order is filter texture delay space"`; `"invalid order falls back to default"`; `"all 24 permutations produce finite output"`; `"order change crossfades without a click"` (Sinus durch die Kette, größter Sample-Sprung während des Umschaltens < 0,05) **(Review Focus 6)**; `"delay tail survives an order change"` (Energie der Fahne 100 ms nach dem Umschalten > 50 % der Energie ohne Umschalten); `"bypass of a block is bit-identical to removing it"` (mit Mix 1 und dann bypass gegen Referenzkette ohne den Block, nach Ende des Bypass-Crossfades); `"limiter keeps output below -0.3 dBFS"` (Eingang +20 dBFS Rauschen); `"output stage width 0 is mono"`; `"width 1 keeps stereo"`.
- [ ] **Step 2 bis 5:** Commit `engine: add effect chain with free order, bypass, output stage and limiter`.

---

## Phase 4: Engine-Integration

### Task 15: Engine (Rendern, Paraphonie, Modulation, Determinismus)

**Files:** Create `engine/EngineParams.h`, `engine/Engine.h/.cpp`, `tests/test_Engine.cpp`.

**Interfaces:**
- Consumes: alle Bausteine aus den Tasks 4 bis 14.
- Produces: 
  - `struct EngineParams { /* alle Klangparameter: 4 × OscParams {Waveform wave; float shape; OscMode mode; float semitones; float cents; float level; float pan; bool mute; float phaseOffset;}, root, EnvParams, 4 × LfoParams, 4 × DriftParams, 2 × RandomParams, filter/texture/delay/space/output-Parameter, FxOrder, bypass[4], std::array<ModSlot,32>, std::array<bool,4> groupOn, std::uint32_t seed, bool freeze */ };`
  - `class Engine { void prepare(double sr, int maxBlock); void setParams(const EngineParams&); void noteOn(int note, float velocity); void noteOff(int note, float releaseVelocity); void allNotesOff(); void controlChange(int cc, float v); void pitchBend(float v); void aftertouch(float v); void process(float* l, float* r, int n, const HostTime&); struct Meter { float lfo[4]; float drift[4]; float random[2]; float envelope; }; const Meter& meter() const; };`
  - Gate der Envelope: an bei `anyHeld()` 0→1, aus bei 1→0. Oszillator-Tonhöhe: AUTO = `root + semitones + cents`; MIDI/BOTH mit gehaltener Note = `note + semitones + cents`. Pegel: MIDI-Oszillator = `level × envelope`, AUTO und BOTH = `level`.

- [ ] **Step 1: Tests:**
  - `"auto oscillators sound immediately without midi"`: ab Sample 0 nach `prepare` RMS > −40 dBFS binnen 100 ms. **(Review Focus 7)**
  - `"midi oscillator is silent without a note and sounds with one"`.
  - `"both oscillator keeps its level on note off"`: Pegel vor Note, während und nach Note gleich (±0,1 dB), Tonhöhe wechselt.
  - `"envelope is legato"`: zweite Note startet die Hüllkurve nicht neu; Release erst nach der letzten Note-Off.
  - `"note storm does not hang"`: 1000 zufällige Note-On/Off (Seed fest) inkl. mehr als 4 gleichzeitig, danach `allNotesOff`, dann nach 5 s Release RMS < −90 dBFS. **(Review Focus 1)**
  - `"identical output for block sizes 1, 7, 64, 256, 4096"` mit fester Parametermenge, Note-Folge und Seed: bitgleich. **(Review Focus 3)**
  - `"prepare twice with another sample rate stays finite"`.
  - `"same seed same audio, different seed different audio"` bei Matrix mit Drift auf Pitch und LFO auf Cutoff.
  - `"matrix routes lfo to cutoff"`: LFO 1 → Filter Cutoff messbar im Spektrum (Modulationsseitenbänder).
  - `"modulator on modulator works"`: Drift 1 → LFO 1 Rate ändert die LFO-Frequenz.
  - `"cpu budget"`: 10 s Audio bei 48 kHz, 256 Samples, mit allen Blöcken und gefüllter Matrix, Rechenzeit unter 1 s (Release-Build). Wird in Debug übersprungen.
- [ ] **Step 2 bis 5:** Commit `engine: integrate voices, modulation and effects into the engine`.

---

## Phase 5: Plugin

### Task 16: Parameter, Zustand und Processor

**Files:** Create `plugin/ParameterLayout.h/.cpp`, `plugin/PluginState.h/.cpp`, `plugin/HostTransport.h/.cpp` (Vorlage dubcycling), `tests/plugin/test_ParameterLayout.cpp`, `tests/plugin/test_PluginState.cpp`. Modify `plugin/DubgedriftedProcessor.h/.cpp`.

**Interfaces:**
- Produces: 
  - `juce::AudioProcessorValueTreeState::ParameterLayout createLayout();` Automatisierbar: alle Klangparameter außer dem Inhalt der Matrix, dazu `slotAmount1..slotAmount8` (Tab A, −1..+1). Parameter-IDs stabil und versioniert (`dd.osc1.wave` usw.).
  - `struct PluginState { std::uint32_t seed; bool randomSeedOnLoad; FxOrder order; std::array<bool,4> bypass; std::array<ModSlot,32> slots; std::array<juce::String,4> groupNames; std::array<int,8> ccAssignments; /* Parameterwerte liegen im APVTS */ };` `juce::ValueTree toTree(const PluginState&)`, `std::optional<PluginState> fromTree(const juce::ValueTree&)`.
  - `EngineParams buildEngineParams(const juce::AudioProcessorValueTreeState&, const PluginState&)`.
  - Processor: MIDI aus dem Puffer an `Engine`, `HostTime` aus `getPlayHead()`, Zustand per `getStateInformation`/`setStateInformation`.

- [ ] **Step 1: Tests:** `"every parameter id is unique and stable"` (Liste fest im Test, Abweichung bricht den Test); `"slot amounts 1 to 8 are automatable, 9 to 32 are not"`; `"state round trip is exact"` (alle 32 Slots, Gruppennamen, Reihenfolge, Seed); `"state with unknown future keys is read, unknown values fall back to defaults"`; `"invalid fx order in state falls back to default"`; `"processor renders audio for a note-on in the midi buffer"` (Processor ohne Editor in einem Test-Host, `processBlock` mit MidiBuffer); `"processor without playhead info does not crash"` **(Review Focus 2)**; `"setStateInformation with garbage does not crash and keeps the old state"`.
- [ ] **Step 2 bis 5:** `validate` ausführen (muss weiter 0 Fehler melden). Commit `plugin: add parameters, state and processor wiring`.

### Task 17: Bank-System für Presets

**Files:** Create `plugin/presets/BankFormat.h/.cpp`, `plugin/presets/BankStore.h/.cpp`, `plugin/presets/BankArchive.h/.cpp`, `tests/plugin/test_BankFormat.cpp`, `tests/plugin/test_BankStore.cpp`, `tests/plugin/test_BankArchive.cpp`. Vorlage: `E:\Repos\dubcycling\plugin\presets\*` mit Anpassungen laut Spec 7.2.

**Interfaces:**
- Produces: 
  - `constexpr int kBankVersion = 1; kMaxPresetNameLength = 32; kMaxBankNameLength = 64; kMaxPresetsPerBank = 1024;`
  - `enum class Category { Atmospheres, Drones, DubAtmospheres, ShimmerSpaces, RhythmicMotion, Experimental };`
  - `struct Preset { juce::String name; Category category; juce::StringArray tags; juce::String author, description; PluginState state; juce::var parameters; /* Parameter-ID → Wert */ };` `struct Bank { int version; std::vector<Preset> presets; bool readOnly; };`
  - Funktionen wie in der Vorlage: `presetNameProblem`, `bankNameProblem`, `isPortableFileName`, `bankToJson`, `bankFromJson` (→ `BankParseResult`), `presetFingerprint(const Preset&)` (ohne Autor und Beschreibung).
  - `class BankStore` mit `listBanks`, `loadBank`, `savePreset`, `createBank`, `defaultRoot() -> Dokumente/Dubgedrifted/Presets`; `std::vector<Bank> factoryBanks()` liest die mitgelieferte, schreibgeschützte Bank.
  - `exportBank(store, bank, zip)` und `importBank(store, zip, importedName)` (nur `bank.json` im Archiv).
  - Metadatum für NKS: `std::array<std::array<juce::String,8>,N> nksPages` (Parameter-IDs in 8er-Seiten), wird gespeichert, aber noch nicht genutzt.

- [ ] **Step 1: Tests** (aus dubcycling übernehmen und anpassen, Samples-Tests entfallen): `"preset round trips exactly with 17 digit doubles"`; `"newer version is refused and not overwritten"`; `"truncated json counts as damaged"`; `"json deeper than 64 levels counts as damaged"`; `"numbers out of range are clamped"`; `"bad entries are skipped and counted, valid ones load"`; `"reserved windows names are rejected"` (`con`, `com1`, `nul.txt`); `"duplicate preset name is rejected case insensitively"`; `"saving into a bank with unreadable entries is refused"`; `"read-only bank refuses save"`; `"fingerprint ignores author and description but not parameters or seed"`; `"zip import rejects path traversal, symlinks and oversized entries"`; `"zip round trip equals source"`; `"unknown category falls back to Experimental"`. **(Review Focus 5)**
- [ ] **Step 2 bis 5:** Commit `plugin: add preset bank system adapted from dubcycling`.

### Task 18: Werkspresets

**Files:** Create `plugin/presets/factory/Factory.bank.json` (als Ressource ins Plugin gebunden), `tools/make_factory_bank.py` (optional, nur falls die Datei generiert wird), `tests/plugin/test_FactoryBank.cpp`.

- [ ] **Step 1: Tests:** `"factory bank parses without skipped entries"`; `"at least 20 and at most 30 presets"`; `"every category has at least 3 presets"`; `"names are unique"`; `"every preset renders finite non-silent audio for 10 seconds"` (Engine offline, Seed aus dem Preset, RMS > −60 dBFS, Spitze < −0,3 dBFS); `"no preset needs midi to make sound"` für die Kategorien Atmospheres, Drones, Shimmer Spaces, Dub Atmospheres (mindestens ein AUTO-Oszillator).
- [ ] **Step 2:** Presets erstellen: die zwölf Namen aus Spec 7.2 plus mindestens acht weitere, darunter 3 bis 4 für Rhythmic Motion (Namen vom Nutzer bestätigen lassen). Jedes Preset ist ein fester Seed mit Notizen zum Klangziel in `description`.
- [ ] **Step 3:** Tests grün. **Step 4:** Commit `presets: add factory bank`.

---

## Phase 6: Oberfläche

### Task 19: Look, Editor-Rahmen, CpuMeter, Ansichtswechsel

**Files:** Create `plugin/ui/PanelLook.h/.cpp`, `plugin/ui/CpuMeter.h/.cpp` (aus dubcycling), `plugin/ui/Editor.h/.cpp` (ersetzt die leere Hülle), `tests/plugin/test_Editor.cpp`.

**Interfaces:**
- Produces: `class PanelLook` (Namespace `dd::ui`, wie in dubcycling, Segmentregler bipolar und unipolar); `class Editor : public juce::AudioProcessorEditor` mit `enum class View { Edit, Performance }`, `void setView(View)`, `View view() const`; Startgröße 1200 × 760, skalierbar von 900 × 560 bis 1800 × 1400; Kopfzeile mit Platzhalter für PresetBar, Ansichtsumschalter und CpuMeter.

- [ ] **Step 1: Tests:** `"editor opens at 1200 by 760"`; `"view toggle switches visible content"`; `"editor survives resize to the limits"`; `"cpu meter shows a value between 0 and 100"`; `"editor can be created and destroyed 20 times without leaks"` (JUCE-Leak-Detector).
- [ ] **Step 2 bis 5:** Commit `ui: add panel look, cpu meter and editor frame with view switch`.

### Task 20: Edit-Ansicht (Oszillatoren, Effektkette, Modulationsquellen)

**Files:** Create `plugin/ui/OscPanel.h/.cpp`, `plugin/ui/FxList.h/.cpp` (aus dubcycling, auf vier Blöcke und Bypass statt Region-Schalter angepasst), `plugin/ui/FxPanel.h/.cpp`, `plugin/ui/ModPanel.h/.cpp`, `plugin/ui/ModScope.h/.cpp`, `tests/plugin/test_EditView.cpp`.

**Interfaces:**
- Produces: `OscPanel` (vier Streifen: Wellenform-Auswahl, Shape, Modus AUTO/MIDI/BOTH, Pitch mit Notenname, Fine, Level, Pan, Mute, Phasenversatz; bei MIDI/BOTH Anzeige der aktuellen Note); `FxList` mit `std::function<void(const FxOrder&)> onOrderChanged` (Änderung erst beim Loslassen, wie in der Vorlage) und `onBypass(FxBlock, bool)`; `FxPanel` zeigt die Regler des gewählten Blocks (Shimmer und Reverb im selben Block); `ModPanel` mit Reitern LFO 1 bis 4, Drift, Random, Envelope; `ModScope` zeichnet den Verlauf der letzten Sekunden bzw. bei Perioden über 30 s einen Positionspunkt. Alle Regler hängen per `SliderAttachment` an den Parametern. Modulierte Regler zeigen den modulierten Wert als hellen Streifen (Werte aus `Engine::meter()` über Atomics, 30 Hz-Timer).

- [ ] **Step 1: Tests:** `"fx list drag changes order only on drop"`; `"dropping a row yields a valid permutation"`; `"fx list works without selection"`; `"osc mode buttons write the parameter"`; `"pitch label shows note name for the root"` (Root C3 + 0 → `C3`, +1 → `C#3`); `"scope draws without data and with nan input"`; `"scope switches to position dot above 30 s period"`.
- [ ] **Step 2 bis 5:** Commit `ui: add edit view panels for oscillators, effects and modulators`.

### Task 21: Matrix-Ansicht

**Files:** Create `plugin/ui/MatrixPanel.h/.cpp`, `plugin/ui/SlotRow.h/.cpp`, `tests/plugin/test_MatrixPanel.cpp`.

**Interfaces:**
- Produces: `class MatrixPanel` mit Reitern **A bis D** (je 8 Slots, umbenennbar per Doppelklick, Namen in `PluginState::groupNames`) und **Alle** (nur belegte Slots); je Zeile: Nummer als An/Aus, Source, Amount (bipolarer Segmentregler), Destination (Menü nach Block gruppiert), Amount-Mod-Quelle, Polarität; Gruppen-Schalter und Belegungsanzeige am Reiter; Doppelklick leert die Zeile; Amounts der Slots 1 bis 8 hängen an den automatisierbaren Parametern, 9 bis 32 an `PluginState`. `std::function<void(int slot, const ModSlot&)> onSlotChanged`.

- [ ] **Step 1: Tests:** `"tab shows eight rows, all tab shows only used slots"`; `"double click on a row clears it"`; `"group switch disables all eight slots without clearing"`; `"tab badge shows number of used slots"`; `"rename tab stores the name in the state"`; `"slot amounts 1 to 8 follow automation"`; `"destination menu lists every target exactly once"`; `"empty name for a tab falls back to A to D"`.
- [ ] **Step 2 bis 5:** Commit `ui: add matrix panel with four named groups and all view`.

### Task 22: Performance-Ansicht

**Files:** Create `plugin/ui/PerformanceView.h/.cpp`, `plugin/ui/SpectrumView.h/.cpp`, `plugin/ui/VectorScope.h/.cpp`, `plugin/ui/Spectrogram.h/.cpp`, `plugin/ui/ModStrip.h/.cpp`, `plugin/ScopeBuffer.h` (lock-freier Ringpuffer Audiothread → UI), `tests/plugin/test_Performance.cpp`.

**Interfaces:**
- Produces: `class ScopeBuffer { void push(const float* l, const float* r, int n); /* Audiothread */ int read(float* l, float* r, int maxN); /* UI-Thread */ };` Ringpuffer ohne Lock und ohne Allokation, Überlauf verwirft die ältesten Daten. Gemeinsames Zellenraster (Spec 7.1): `constexpr int kCellPitch = 5, kCellSize = 4;` und `struct CellGrid { int cols, rows; void paintCell(juce::Graphics&, int cx, int cy, juce::Colour) const; }` (zeichnet bei Skalierung proportional mit); alle drei Graphen nutzen es mit denselben Konstanten. `SpectrumView` (FFT 2048 bis 4096, UI-Thread, 90 logarithmische Bänder × 24 Segmente plus 3 Beschriftungszeilen), `VectorScope` (36 × 36 Zellen mit Nachleuchten), `Spectrogram` (90 × 30 Zellen über 60 s, eine Spalte pro Update), `ModStrip` (aktive Quellen aus `Engine::meter()`). Die drei Graphen und der Timer rechnen nichts, solange das Fenster nicht sichtbar oder die Edit-Ansicht aktiv ist. Feste Regler: Output-Volume, Delay-Feedback, Reverb-Mix, Shimmer-Mix, Filter-Cutoff, Reverb-Freeze, Oszillator-Modus pro Oszillator, Bypass der vier Blöcke (alle an dieselben Parameter gebunden wie in der Edit-Ansicht).

- [ ] **Step 1: Tests:** `"scope buffer returns what was pushed in order"`; `"scope buffer overflow drops the oldest data and never blocks"`; `"scope buffer is safe for one producer and one consumer"` (zwei Threads, 1 Mio. Blöcke, keine Datenverfälschung); `"spectrum of a 1 kHz sine peaks at 1 kHz"` (±1 Bin); `"vector scope draws silence and nan without crashing"`; `"all three graphs use the same cell pitch and size"` (Zellenbreite und -höhe gleich `kCellPitch`, Zellgröße `kCellSize`); `"spectrum has 90 bands and 24 segments, bands are log spaced"`; `"spectrogram shifts by one column per update and keeps 90 x 30 cells"`; `"vector scope cells fade after the samples stop"`; `"hidden window or edit view does no analysis work"` (Timer läuft nicht, FFT wird nicht aufgerufen); `"performance controls share parameters with the edit view"` (Änderung in einer Ansicht erscheint in der anderen).
- [ ] **Step 2 bis 5:** Commit `ui: add performance view with spectrum, vector scope and spectrogram`.

### Task 23: Preset-Leiste

**Files:** Create `plugin/ui/PresetBar.h/.cpp` (Basis dubcycling), `tests/plugin/test_PresetBar.cpp`. Modify `plugin/ui/Editor.cpp` (PresetBar einsetzen).

**Interfaces:**
- Produces: `class PresetBar` mit Bank-Feld, Preset-Feld, Kategorie-Filter, Tag-Filter, Suche, Vor/Zurück, SAVE, SAVE AS, Bank-Menü (neu, Import, Export); Rückfrage bei ungespeicherten Änderungen über `presetFingerprint`; harter Preset-Wechsel mit Ausblenden (50 ms) im Processor; Werksbank ist nicht überschreibbar (SAVE leitet auf SAVE AS um); `Seed beim Laden zufällig` als Schalter im Preset.

- [ ] **Step 1: Tests:** `"loading with unsaved changes asks first"`; `"saving over the factory bank is redirected to save as"`; `"category and tag filters narrow the list, search is case insensitive"`; `"next and previous wrap around"`; `"load applies parameters, seed, order, slots and group names"`; `"random seed on load changes the seed each time, fixed seed does not"`; `"damaged bank shows a message and changes nothing"`.
- [ ] **Step 2 bis 5:** Commit `ui: add preset bar with filters and unsaved-change guard`.

---

## Phase 7: Abschluss

### Task 24: Validierung, README und Release-Probelauf

**Files:** Create `README.md`, `docs/building.md`. Modify `docs/spec.md` (Status der Annahmen auf entschieden bzw. korrigiert).

- [ ] **Step 1:** `build.ps1 all` auf Windows: Build, alle Tests, Validator, pluginval Level 5 → 0 Fehler, 0 Warnungen von pluginval.
- [ ] **Step 2:** Plugin in einem echten Host (Ableton Live) laden: Preset wechseln, Effektreihenfolge ziehen, Matrix-Slot anlegen, Automation von Slot 1 aufnehmen, Projekt speichern und neu laden, Bounce mit gleichem Seed zweimal und auf Bitgleichheit prüfen (`fc /b`).
- [ ] **Step 3:** CpuMeter im Host mit dem aufwändigsten Werkspreset prüfen: unter 10 % eines Kerns bei 48 kHz, 256 Samples. Bei Überschreitung ein Profil erstellen und vor dem Release beheben (Task im Anschluss anlegen).
- [ ] **Step 4:** README (Funktionen, Build, Lizenz AGPL-3.0, Hinweis, dass macOS und Linux nur in der CI getestet sind, solange es keinen Host-Test dort gab).
- [ ] **Step 5:** Commit `docs: add readme and building guide`; Tag `v0.1.0` erst nach Anlegen des GitHub-Remotes und grünem CI-Lauf.

---

## Nach Version 1 (nicht Teil dieses Plans)

Note-Generator, Unisono pro Oszillator, Matrix-Zuweisung durch Ziehen auf Regler, Curve pro Routing, NKS (Lizenz klären, Preview-Audio, 8er-Seiten aus dem Metadatum), Wavetable, Undo/Redo, frei wählbare Performance-Regler.

## Self-Review

- **Spec-Abdeckung:** Plattformen, Lizenz, Framework, Validierung (Tasks 1 bis 3, 24); paraphone Vergabe, Modi, MIDI-Werte (4, 9, 15); Oszillatoren, Mixer, Phasenversatz (4); Filter (10); Texture mit Bitcrush (11); Delay (12); Reverb, Freeze, Shimmer parallel (13); freie Reihenfolge, Bypass, Output, Limiter (14); LFO inklusive Relative Randomness, Sync bis 64 Takte, Host Lock, Retrigger (6); Drift und Random (7); Envelope (5); Matrix mit 32 Slots, Amount-Mod, Modulator-auf-Modulator (8); Seed und Determinismus (4, 6, 12, 13, 15); Automation Tab A (16); Presets, Bänke, Werkspresets (17, 18); NKS-Metadaten vorbereitet (17); Look, Ansichten, Matrix-UI, Performance-Ansicht, CpuMeter (19 bis 23); CPU-Ziel (15, 24).
- **Lücke bewusst offen:** Layout der Performance-Ansicht und Glättung der Delay-Zeit-Modulation stehen in der Spec als offen. Task 22 legt ein erstes Layout fest, das mit dem Nutzer abzustimmen ist; die Delay-Zeit gleitet über das bestehende Verhalten von `TapeDelay` (Task 12, Klick-Test).
- **Typkonsistenz:** `SyncDivision`, `HostTime`, `SourceValues`, `TargetValues`, `FxOrder` und `EngineParams` werden in den früheren Tasks definiert und später unverändert verwendet; `Engine::meter()` (Task 15) speist `ModScope` und `ModStrip` (Tasks 20, 22).
- **Proportion:** Der Plan beschreibt Schnittstellen und Testnamen mit den Werten der Spec, keine Funktionskörper.
