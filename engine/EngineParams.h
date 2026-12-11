#pragma once
#include <array>
#include <cstdint>
#include "engine/Envelope.h"
#include "engine/Lfo.h"
#include "engine/ModMatrix.h"
#include "engine/Oscillator.h"
#include "engine/Sync.h"
#include "engine/VoiceAllocator.h"
#include "engine/fx/FxChain.h"

namespace dd {

// Alle Klangparameter der Engine (spec 2 bis 5). Reine Daten; die Engine säubert alles beim Gebrauch
// (nicht endliche Werte fallen auf den Standardwert zurück, der Rest wird auf den Bereich geklemmt).

struct OscParams
{
    Waveform wave = Waveform::Saw;
    // Wave Shape, -1..+1 (Versatz). Tonale Formen: Überblendposition = Basis + shape mit der Basis
    // Sine 0, Triangle 1/3, Saw 2/3, Square 1 (Reihe Sine -> Triangle -> Saw -> Square, geklemmt 0..1).
    // Noise: Farbe = 1 + shape (0 = weiß, -1 = dunkel).
    float shape = 0.0f;
    OscMode mode = OscMode::Auto;
    float semitones = 0.0f; // relativ zu root (AUTO, BOTH ohne Note) bzw. zur Note
    float cents = 0.0f;
    float level = 0.5f; // 0..1
    float pan = 0.0f;   // -1..1
    bool mute = false;
    float phaseOffset = 0.0f; // Stereo Width 0..1, 1 = 120 Grad Phasenversatz rechts
};

struct DriftParams
{
    float rateHz = 0.1f;    // Drift::kMinRateHz..kMaxRateHz
    float range = 1.0f;     // 0..1
    float smoothing = 0.0f; // 0..1
};

struct RandomParams
{
    bool slew = false;
    float rateHz = 1.0f;
    bool tempoSync = false;
    SyncDivision division{9};
    float slewTime = 0.1f;    // Sekunden
    bool noteTrigger = false; // neue MIDI-Note erzwingt einen neuen Wert
};

struct FilterParams
{
    float cutoffHz = 20000.0f; // 20..20000
    float resonance = 0.0f;    // 0..1
    float type = 0.0f;         // 0..1 (LP -> BP -> HP, Notch siehe FilterBlock)
    float drive = 0.0f;        // 0..1
    float mix = 1.0f;          // 0..1
};

struct TextureParams
{
    float saturation = 0.0f;         // 0..1
    float resonatorFreqHz = 1000.0f; // 20..20000
    float resonatorFeedback = 0.0f;  // 0..0,98
    float bitDepth = 16.0f;          // 1..16
    float crushRate = 1.0f;          // 1..64
    float crushMix = 0.0f;           // 0..1
    float mix = 1.0f;                // 0..1
};

struct DelayParams
{
    float timeSeconds = 0.5f; // 0,001..TapeDelay::kMaxTimeSeconds
    bool sync = false;
    SyncDivision division{9};
    float feedback = 0.4f; // 0..1,1
    float tone = 0.6f;     // 0..1
    float wow = 0.2f;      // 0..1
    float wetDry = 0.25f;  // 0..1
};

struct ReverbParams
{
    float size = 0.5f;    // 0..1
    float decay = 3.0f;   // 0,1..60 s
    float damping = 0.3f; // 0..1
    float mix = 0.25f;    // 0..1
};

struct ShimmerParams
{
    float amount = 0.5f;     // 0..1
    float mix = 0.0f;        // 0..1
    float feedback = 0.5f;   // 0..0,95
    float semitones = 12.0f; // -24..24
    float diffusion = 0.7f;  // 0..1
    float toneHz = 6000.0f;  // 200..18000
};

struct OutputParams
{
    float pan = 0.0f;      // -1..1
    float width = 1.0f;    // 0..2
    float volumeDb = 0.0f; // -60..12
};

struct EngineParams
{
    std::array<OscParams, 4> osc{};
    float root = 48.0f; // globaler Root als MIDI-Notennummer (48 = C3)
    EnvParams env{};
    std::array<LfoParams, 4> lfo{};
    std::array<DriftParams, 4> drift{};
    std::array<RandomParams, 2> random{};
    FilterParams filter{};
    TextureParams texture{};
    DelayParams delay{};
    ReverbParams reverb{};
    ShimmerParams shimmer{};
    OutputParams output{};
    FxOrder order = defaultFxOrder();
    std::array<bool, 4> bypass{}; // Index = FxBlock
    std::array<ModSlot, kNumSlots> slots{};
    std::array<bool, 4> groupOn{true, true, true, true};
    std::array<int, 8> ccAssign{}; // CC-Nummer pro CC-Slot (0 = frei)
    std::uint32_t seed = 1;        // Preset-Seed; wirkt ab dem nächsten prepare() oder reseed()
    bool freeze = false;
};

} // namespace dd
