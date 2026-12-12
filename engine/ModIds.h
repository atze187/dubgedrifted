#pragma once

namespace dd {

// Modulationsquellen (spec 4.1). Werte in SourceValues: bipolare Quellen (Lfo, Drift, Random,
// PitchBend) liegen in -1..+1, unipolare (Envelope, Note, Velocity, ReleaseVelocity, Aftertouch,
// ModWheel, Cc) in 0..1.
//
// APPEND-ONLY: nie einfuegen, nie umordnen, nie umnummerieren. Die Ganzzahlen stehen in jedem
// gespeicherten Host-Zustand, in Nutzer- und Werksbanken (bank.json) und im Preset-Fingerabdruck.
// Neue Quellen nur direkt vor Count anhaengen. Festgeschrieben durch die static_asserts unten und
// tests/plugin/test_ModContract.cpp.
enum class Source : int
{
    None,
    Lfo1, Lfo2, Lfo3, Lfo4,
    Drift1, Drift2, Drift3, Drift4,
    Random1, Random2,
    Envelope,
    Note, Velocity, ReleaseVelocity, Aftertouch, ModWheel, PitchBend,
    Cc1, Cc2, Cc3, Cc4, Cc5, Cc6, Cc7, Cc8,
    Count
};

// Modulationsziele (spec 4.4). Die Reihenfolge ist Teil des Vertrags (Tabelle in ModMatrix.cpp).
//
// APPEND-ONLY: nie einfuegen, nie umordnen, nie umnummerieren (auch nicht im Oszillator-Block, obwohl
// die Engine dort Schritt 6 pro Oszillator, Lfo1Rate + 3 i und Drift1Rate + 2 i annimmt). Die
// Ganzzahlen stehen in jedem gespeicherten Host-Zustand, in Nutzer- und Werksbanken und im
// Preset-Fingerabdruck. Neue Ziele nur direkt vor Count anhaengen (nach Drift4Range). Festgeschrieben
// durch die static_asserts unten und tests/plugin/test_ModContract.cpp.
enum class Target : int
{
    Osc1Pitch, Osc1FineTune, Osc1Level, Osc1Pan, Osc1StereoWidth, Osc1WaveShape,
    Osc2Pitch, Osc2FineTune, Osc2Level, Osc2Pan, Osc2StereoWidth, Osc2WaveShape,
    Osc3Pitch, Osc3FineTune, Osc3Level, Osc3Pan, Osc3StereoWidth, Osc3WaveShape,
    Osc4Pitch, Osc4FineTune, Osc4Level, Osc4Pan, Osc4StereoWidth, Osc4WaveShape,

    FilterCutoff, FilterResonance, FilterDrive, FilterMix,

    TextureSaturationAmount, TextureResonatorFrequency, TextureResonatorFeedback,
    TextureBitDepth, TextureCrushRate, TextureCrushMix, TextureMix,

    DelayTime, DelayFeedback, DelayWetDry, DelayFilter, DelayModDepth,

    ReverbSize, ReverbDecay, ReverbDamping, ReverbMix,

    ShimmerAmount, ShimmerMix, ShimmerFeedback, ShimmerPitchShift, ShimmerDiffusion, ShimmerTone,

    OutputPan, OutputWidth, OutputVolume,

    Lfo1Rate, Lfo1Depth, Lfo1Phase,
    Lfo2Rate, Lfo2Depth, Lfo2Phase,
    Lfo3Rate, Lfo3Depth, Lfo3Phase,
    Lfo4Rate, Lfo4Depth, Lfo4Phase,
    Drift1Rate, Drift1Range,
    Drift2Rate, Drift2Range,
    Drift3Rate, Drift3Range,
    Drift4Rate, Drift4Range,

    Count
};

// Vertrag der gespeicherten Ganzzahlen: bricht der Build hier, wurde ein Wert verschoben. Nicht die
// Zahlen hier anpassen, sondern die Aenderung zuruecknehmen (oder an Count anhaengen).
static_assert(static_cast<int>(Source::None) == 0 && static_cast<int>(Source::Lfo1) == 1
              && static_cast<int>(Source::Drift1) == 5 && static_cast<int>(Source::Random1) == 9
              && static_cast<int>(Source::Envelope) == 11 && static_cast<int>(Source::Note) == 12
              && static_cast<int>(Source::PitchBend) == 17 && static_cast<int>(Source::Cc1) == 18
              && static_cast<int>(Source::Cc8) == 25, "Source integers are saved state: append only");
static_assert(static_cast<int>(Source::Count) == 26, "Source::Count changed: appended? update the pinned test");
static_assert(static_cast<int>(Target::Osc1Pitch) == 0 && static_cast<int>(Target::Osc4WaveShape) == 23
              && static_cast<int>(Target::FilterCutoff) == 24 && static_cast<int>(Target::TextureMix) == 34
              && static_cast<int>(Target::DelayTime) == 35 && static_cast<int>(Target::ReverbSize) == 40
              && static_cast<int>(Target::ShimmerAmount) == 44 && static_cast<int>(Target::OutputPan) == 50
              && static_cast<int>(Target::OutputVolume) == 52 && static_cast<int>(Target::Lfo1Rate) == 53
              && static_cast<int>(Target::Lfo4Phase) == 64 && static_cast<int>(Target::Drift1Rate) == 65
              && static_cast<int>(Target::Drift4Range) == 72, "Target integers are saved state: append only");
static_assert(static_cast<int>(Target::Count) == 73, "Target::Count changed: appended? update the pinned test");

// Gruppen fuer das Ziel-Menue der UI.
constexpr int kNumTargetGroups = 8;

const char* targetName(Target t);   // eindeutig, lesbar ("Filter Cutoff"); ungueltig -> "None"
int targetGroup(Target t);          // 0..7: Oscillators, Filter, Texture, Delay, Reverb, Shimmer, Output, Modulators; ungueltig -> -1
const char* targetGroupName(int group);

// Vollausschlag von Amount 1.0 in der natuerlichen Einheit des Ziels (Oktaven, Halbtoene, Cent,
// Bit, Samples, dB; sonst 1.0). Der Verbraucher klemmt auf den Parameterbereich, die Matrix nicht.
float targetRange(Target t);

} // namespace dd
