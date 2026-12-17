#include "engine/Engine.h"
#include <algorithm>
#include <cmath>
#include "engine/DspMath.h"
#include "engine/Rng.h"
#include "engine/fx/TapeDelay.h"

namespace dd {

namespace {

constexpr int kNumTargets = static_cast<int>(Target::Count);
constexpr int kOscTargetStride = 6; // Pitch, FineTune, Level, Pan, StereoWidth, WaveShape
constexpr double kDefaultBpm = 120.0;
constexpr float kVoiceRampSec = 0.005f;   // Voice-Gain: Einblenden, Ausblenden, Ducking beim Stehlen
constexpr float kSustainSmoothSec = 0.01f; // Glättung von Sustain-Änderungen
constexpr float kMinPitch = -48.0f;        // MIDI-Notennummern, Grenzen der Gesamttonhöhe
constexpr float kPitchBendSemitones = 2.0f; // fest verdrahteter Pitch-Bend-Umfang auf MIDI- und BOTH-Oszillatoren (spec 2)
constexpr float kMaxPitch = 160.0f;

// Bereiche für die Reverb-Decay- und Shimmer-Tone-Ziele (logarithmisch normiert 0..1).
constexpr float kDecayMin = 0.1f, kDecayMax = 60.0f;
constexpr float kToneMin = 200.0f, kToneMax = 18000.0f;

float fin(float v, float def) { return std::isfinite(v) ? v : def; }
float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

Target oscTarget(int osc, int k) { return static_cast<Target>(osc * kOscTargetStride + k); }
Target lfoTarget(int lfo, int k) { return static_cast<Target>(static_cast<int>(Target::Lfo1Rate) + lfo * 3 + k); }
Target driftTarget(int d, int k) { return static_cast<Target>(static_cast<int>(Target::Drift1Rate) + d * 2 + k); }

struct Limits
{
    float lo, hi, def;
};

// Natürlicher Bereich und Standardwert jedes Ziels. Der Standardwert ersetzt einen nicht endlichen
// Basiswert; das Ergebnis der Modulation wird immer auf [lo, hi] geklemmt.
Limits limitsFor(Target t)
{
    const int i = static_cast<int>(t);
    if (i < static_cast<int>(Target::FilterCutoff))
    {
        switch (i % kOscTargetStride)
        {
        case 0: return {-96.0f, 96.0f, 0.0f};     // Pitch: Halbtöne relativ
        case 1: return {-1200.0f, 1200.0f, 0.0f}; // Fine Tune: Cent
        case 2: return {0.0f, 1.0f, 0.5f};        // Level
        case 3: return {-1.0f, 1.0f, 0.0f};       // Pan
        case 4: return {0.0f, 1.0f, 0.0f};        // Stereo Width (1 = 120 Grad)
        default: return {-1.0f, 1.0f, 0.0f};      // Wave Shape (Versatz)
        }
    }
    if (i >= static_cast<int>(Target::Lfo1Rate) && i < static_cast<int>(Target::Drift1Rate))
    {
        switch ((i - static_cast<int>(Target::Lfo1Rate)) % 3)
        {
        case 0: return {Lfo::kMinRateHz, Lfo::kMaxRateHz, 1.0f};
        case 1: return {0.0f, 1.0f, 1.0f};
        default: return {0.0f, 1.0f, 0.0f};
        }
    }
    if (i >= static_cast<int>(Target::Drift1Rate) && i < kNumTargets)
    {
        if ((i - static_cast<int>(Target::Drift1Rate)) % 2 == 0)
            return {Drift::kMinRateHz, Drift::kMaxRateHz, 0.1f};
        return {0.0f, 1.0f, 1.0f};
    }
    switch (t)
    {
    case Target::FilterCutoff: return {20.0f, 20000.0f, 20000.0f};
    case Target::FilterResonance: return {0.0f, 1.0f, 0.0f};
    case Target::FilterDrive: return {0.0f, 1.0f, 0.0f};
    case Target::FilterMix: return {0.0f, 1.0f, 1.0f};
    case Target::TextureSaturationAmount: return {0.0f, 1.0f, 0.0f};
    case Target::TextureResonatorFrequency: return {20.0f, 20000.0f, 1000.0f};
    case Target::TextureResonatorFeedback: return {0.0f, 0.98f, 0.0f};
    case Target::TextureBitDepth: return {1.0f, 16.0f, 16.0f};
    case Target::TextureCrushRate: return {1.0f, 64.0f, 1.0f};
    case Target::TextureCrushMix: return {0.0f, 1.0f, 0.0f};
    case Target::TextureMix: return {0.0f, 1.0f, 1.0f};
    case Target::DelayTime: return {0.001f, TapeDelay::kMaxTimeSeconds, 0.5f};
    case Target::DelayFeedback: return {0.0f, 1.1f, 0.4f};
    case Target::DelayWetDry: return {0.0f, 1.0f, 0.25f};
    case Target::DelayFilter: return {0.0f, 1.0f, 0.6f};
    case Target::DelayModDepth: return {0.0f, 1.0f, 0.2f};
    case Target::ReverbSize: return {0.0f, 1.0f, 0.5f};
    case Target::ReverbDecay: return {kDecayMin, kDecayMax, 3.0f};
    case Target::ReverbDamping: return {0.0f, 1.0f, 0.3f};
    case Target::ReverbMix: return {0.0f, 1.0f, 0.25f};
    case Target::ShimmerAmount: return {0.0f, 1.0f, 0.5f};
    case Target::ShimmerMix: return {0.0f, 1.0f, 0.0f};
    case Target::ShimmerFeedback: return {0.0f, 0.95f, 0.5f};
    case Target::ShimmerPitchShift: return {-24.0f, 24.0f, 12.0f};
    case Target::ShimmerDiffusion: return {0.0f, 1.0f, 0.7f};
    case Target::ShimmerTone: return {kToneMin, kToneMax, 6000.0f};
    case Target::OutputPan: return {-1.0f, 1.0f, 0.0f};
    case Target::OutputWidth: return {0.0f, 2.0f, 1.0f};
    case Target::OutputVolume: return {kMinVolumeDb, 12.0f, 0.0f};
    default: return {0.0f, 1.0f, 0.0f};
    }
}

bool isOctaveTarget(Target t)
{
    const int i = static_cast<int>(t);
    if (t == Target::FilterCutoff || t == Target::TextureResonatorFrequency || t == Target::DelayTime)
        return true;
    if (i >= static_cast<int>(Target::Lfo1Rate) && i < static_cast<int>(Target::Drift1Rate))
        return (i - static_cast<int>(Target::Lfo1Rate)) % 3 == 0;
    if (i >= static_cast<int>(Target::Drift1Rate) && i < kNumTargets)
        return (i - static_cast<int>(Target::Drift1Rate)) % 2 == 0;
    return false;
}

bool isLfoPhaseTarget(Target t)
{
    const int i = static_cast<int>(t);
    return i >= static_cast<int>(Target::Lfo1Rate) && i < static_cast<int>(Target::Drift1Rate)
        && (i - static_cast<int>(Target::Lfo1Rate)) % 3 == 2;
}

// Logarithmische Normierung lo..hi <-> 0..1
float toLogNorm(float v, float lo, float hi) { return std::log(v / lo) / std::log(hi / lo); }
float fromLogNorm(float n, float lo, float hi) { return lo * std::pow(hi / lo, n); }

// Tonale Wellenformen: Basisposition in der Reihe Sine -> Triangle -> Saw -> Square.
float wavePosition(Waveform w)
{
    switch (w)
    {
    case Waveform::Sine: return 0.0f;
    case Waveform::Triangle: return 1.0f / 3.0f;
    case Waveform::Saw: return 2.0f / 3.0f;
    case Waveform::Square: return 1.0f;
    default: return 0.0f;
    }
}

bool validWave(Waveform w) { return static_cast<int>(w) >= 0 && static_cast<int>(w) <= static_cast<int>(Waveform::Noise); }

ModSlot sanitizeSlot(ModSlot s)
{
    if (!std::isfinite(s.amount))
    {
        s.on = false; // nicht endlicher Amount: Slot wird ignoriert
        s.amount = 0.0f;
    }
    s.amount = std::clamp(s.amount, -1.0f, 1.0f);
    return s;
}

template <std::size_t N>
bool sameArray(const std::array<float, N>& a, const std::array<float, N>& b)
{
    for (std::size_t i = 0; i < N; ++i)
        if (a[i] != b[i])
            return false;
    return true;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Statische Hilfen

float Engine::modulatedValue(Target t, float base, float mod)
{
    const int ti = static_cast<int>(t);
    if (ti < 0 || ti >= kNumTargets)
        return fin(base, 0.0f);
    const Limits lim = limitsFor(t);
    const float m = std::isfinite(mod) ? mod : 0.0f;
    const float b = std::isfinite(base) ? base : lim.def;
    const float range = targetRange(t);

    if (isLfoPhaseTarget(t))
    {
        // Phase: additiv, auf [0, 1) gewickelt
        const double v = static_cast<double>(b) + static_cast<double>(m);
        float w = static_cast<float>(v - std::floor(v));
        if (!(w >= 0.0f && w < 1.0f))
            w = 0.0f;
        return w;
    }

    float v = 0.0f;
    if (isOctaveTarget(t))
        v = std::clamp(b, lim.lo, lim.hi) * std::exp2(m * range);
    else if (t == Target::ReverbDecay)
        v = fromLogNorm(clamp01(toLogNorm(std::clamp(b, lim.lo, lim.hi), kDecayMin, kDecayMax) + m), kDecayMin, kDecayMax);
    else if (t == Target::ShimmerTone)
        v = fromLogNorm(clamp01(toLogNorm(std::clamp(b, lim.lo, lim.hi), kToneMin, kToneMax) + m), kToneMin, kToneMax);
    else if (t == Target::ShimmerFeedback)
        v = b + m * lim.hi; // normiert: Amount 1 = ganzer Bereich 0..0,95
    else
        v = b + m * range; // Einheits-Ziele (range in Halbtönen, Cent, Bit, Samples, dB) und normierte (range 1)
    if (!std::isfinite(v))
        v = lim.def;
    return std::clamp(v, lim.lo, lim.hi);
}

void Engine::sanitizeOutput(float* l, float* r, int n)
{
    for (int i = 0; i < n; ++i)
    {
        if (!std::isfinite(l[i]))
            l[i] = 0.0f;
        if (!std::isfinite(r[i]))
            r[i] = 0.0f;
    }
}

// ---------------------------------------------------------------------------------------------
// Vorbereitung und Parameter

void Engine::prepare(double sampleRate, int maxBlock)
{
    sr_ = (std::isfinite(sampleRate) && sampleRate > 0.0) ? sampleRate : 48000.0;
    maxBlock_ = std::max(1, maxBlock);
    seed_ = params_.seed;
    prepareState();
    prepared_ = true;
}

void Engine::reseed(std::uint32_t seed)
{
    params_.seed = seed;
    seed_ = seed;
    if (prepared_)
        prepareState(); // gleiche Samplerate: keine Allokation (Puffer behalten ihre Größe)
}

void Engine::prepareState()
{
    env_.prepare(sr_);
    sustainCoeff_ = onePoleCoeff(kSustainSmoothSec, sr_);
    voiceStep_ = 1.0f / static_cast<float>(std::max(1L, std::lround(kVoiceRampSec * sr_)));

    for (std::size_t i = 0; i < 4; ++i)
    {
        const auto k = static_cast<std::uint32_t>(i);
        osc_[i].prepare(sr_, Rng::derive(seed_, 400u + k));
        lfo_[i].prepare(sr_, Rng::derive(seed_, 300u + k));
        drift_[i].prepare(sr_, Rng::derive(seed_, 100u + k));
    }
    for (std::size_t i = 0; i < 2; ++i)
        random_[i].prepare(sr_, Rng::derive(seed_, 200u + static_cast<std::uint32_t>(i)));
    midi_.prepare(sr_);

    alloc_ = VoiceAllocator {};
    keyHeld_.fill(false);
    keysHeld_ = 0;
    voice_.fill(Voice {});
    oscState_.fill(OscState {});
    lfoVal_.fill(0.0f);
    driftVal_.fill(0.0f);
    randomVal_.fill(0.0f);
    envVal_ = 0.0f;
    sources_.fill(0.0f);
    mod_.fill(0.0f);

    // Bypass und Freeze vor prepare setzen: die Kette übernimmt sie dann ohne Überblendung.
    for (std::size_t b = 0; b < 4; ++b)
        fx_.setBypass(static_cast<FxBlock>(b), params_.bypass[b]);
    fx_.space().setFreeze(params_.freeze);
    fx_.prepare(sr_, seed_);
    fx_.setOrderImmediate(params_.order);
    sentValid_ = false;

    gridPos_ = 0;
    firstGrid_ = true;
    sampleCounter_ = 0;
    anchorValid_ = false;
    haveLastBlock_ = false;
    stopped_ = false;
    blockHost_ = HostTime {};
    ppqPerSample_ = 0.0;

    sustainSmoothed_ = clamp01(fin(params_.env.sustain, 0.7f));
    appliedValid_ = false;
    applyStaticParams();
    pushModulatorParams();
    meter_ = Meter {};
}

void Engine::setParams(const EngineParams& p)
{
    params_ = p; // p.seed wird erst mit prepare() oder reseed() aktiv (seed_ bleibt)
    if (!prepared_)
        return;
    applyStaticParams();
    // Vor dem ersten Rasterpunkt nach prepare sollen die Modulatoren schon die neuen Werte haben.
    if (firstGrid_)
        pushModulatorParams();
}

// Alles, was nicht im Kontrollraster moduliert wird: Hüllkurvenzeiten, Modi, Matrix, CC-Zuweisungen,
// Reihenfolge, Bypass, Freeze. Wird nur bei Änderung angewandt (setParams darf pro Block kommen).
void Engine::applyStaticParams()
{
    const EnvParams& e = params_.env;
    envSan_.attack = std::max(0.0f, fin(e.attack, 0.005f));
    envSan_.hold = std::max(0.0f, fin(e.hold, 0.0f));
    envSan_.decay = std::max(0.0f, fin(e.decay, 0.2f));
    envSan_.release = std::max(0.0f, fin(e.release, 0.3f));
    envSan_.sustain = sustainSmoothed_;
    env_.setParams(envSan_);

    std::array<OscMode, 4> modes {};
    bool modesChanged = !appliedValid_;
    for (std::size_t i = 0; i < 4; ++i)
    {
        modes[i] = params_.osc[i].mode;
        if (static_cast<int>(modes[i]) < 0 || static_cast<int>(modes[i]) > static_cast<int>(OscMode::Both))
            modes[i] = OscMode::Auto;
        if (appliedValid_ && modes[i] != applied_.osc[i].mode)
            modesChanged = true;
    }
    if (modesChanged)
    {
        alloc_.setModes(modes);
        for (std::size_t i = 0; i < 4; ++i)
        {
            if (appliedValid_ && modes[i] == applied_.osc[i].mode)
                continue;
            voice_[i] = Voice {};
            const int held = alloc_.noteFor(static_cast<int>(i));
            if (modes[i] == OscMode::Midi && held >= 0)
            {
                // Wechsel nach MIDI mit gehaltener Note: einblenden
                voice_[i].note = held;
                voice_[i].target = 1.0f;
                snapOscFreq(static_cast<int>(i));
            }
        }
    }

    for (int i = 0; i < kNumSlots; ++i)
        matrix_.setSlot(i, sanitizeSlot(params_.slots[static_cast<std::size_t>(i)]));
    for (int g = 0; g < 4; ++g)
        matrix_.setGroupEnabled(g, params_.groupOn[static_cast<std::size_t>(g)]);

    for (int s = 0; s < MidiSources::kNumCcSlots; ++s)
    {
        const auto si = static_cast<std::size_t>(s);
        if (!appliedValid_ || params_.ccAssign[si] != applied_.ccAssign[si])
            midi_.setCcAssignment(s, params_.ccAssign[si]);
    }

    fx_.setOrder(params_.order); // gleiche Reihenfolge: wirkungslos
    for (std::size_t b = 0; b < 4; ++b)
        fx_.setBypass(static_cast<FxBlock>(b), params_.bypass[b]);
    fx_.space().setFreeze(params_.freeze);

    applied_ = params_;
    for (std::size_t i = 0; i < 4; ++i)
        applied_.osc[i].mode = modes[i];
    appliedValid_ = true;
}

// LFO-, Drift- und Random-Parameter inklusive der aktuellen Modulation (mod_).
void Engine::pushModulatorParams()
{
    for (int i = 0; i < 4; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        LfoParams lp = params_.lfo[si];
        if (static_cast<int>(lp.shape) < 0 || static_cast<int>(lp.shape) > static_cast<int>(LfoShape::SampleHold))
            lp.shape = LfoShape::Sine;
        lp.rateHz = modulatedValue(lfoTarget(i, 0), lp.rateHz, mod(lfoTarget(i, 0)));
        lp.depth = modulatedValue(lfoTarget(i, 1), lp.depth, mod(lfoTarget(i, 1)));
        lp.phase = modulatedValue(lfoTarget(i, 2), lp.phase, mod(lfoTarget(i, 2)));
        setTargetMeter(lfoTarget(i, 0), lp.rateHz);
        setTargetMeter(lfoTarget(i, 1), lp.depth);
        setTargetMeter(lfoTarget(i, 2), lp.phase);
        lp.rateDrift = clamp01(fin(lp.rateDrift, 0.0f));
        lp.depthDrift = clamp01(fin(lp.depthDrift, 0.0f));
        lp.shapeDrift = clamp01(fin(lp.shapeDrift, 0.0f));
        lfo_[si].setParams(lp);

        const DriftParams& d = params_.drift[si];
        const float driftRate = modulatedValue(driftTarget(i, 0), d.rateHz, mod(driftTarget(i, 0)));
        const float driftRange = modulatedValue(driftTarget(i, 1), d.range, mod(driftTarget(i, 1)));
        setTargetMeter(driftTarget(i, 0), driftRate);
        setTargetMeter(driftTarget(i, 1), driftRange);
        drift_[si].setParams(driftRate, driftRange, clamp01(fin(d.smoothing, 0.0f)));
    }
    for (std::size_t i = 0; i < 2; ++i)
    {
        const RandomParams& r = params_.random[i];
        random_[i].setParams(r.slew, r.rateHz, r.tempoSync, r.division, r.slewTime);
    }
}

// ---------------------------------------------------------------------------------------------
// MIDI

void Engine::noteOn(int note, float velocity)
{
    if (note < 0 || note > 127)
        return;
    midi_.onNoteOn(note, std::isfinite(velocity) ? velocity : 0.0f);
    const bool wasHeld = keysHeld_ > 0;
    const auto ni = static_cast<std::size_t>(note);
    if (!keyHeld_[ni])
    {
        keyHeld_[ni] = true;
        ++keysHeld_;
    }
    if (!wasHeld)
    {
        // Das Gate öffnet wieder (z.B. mitten in der Release-Fahne): losgelassene Noten dürfen mit dem
        // neuen Attack nicht wieder aufleben. Alle MIDI-Oszillatoren ohne gehaltene Note blenden in 5 ms
        // aus; der Oszillator, der die neue Note bekommt, wechselt danach per Ducking die Tonhöhe.
        for (std::size_t i = 0; i < 4; ++i)
            if (applied_.osc[i].mode == OscMode::Midi && alloc_.noteFor(static_cast<int>(i)) < 0)
            {
                voice_[i].target = 0.0f;
                voice_[i].switching = false;
                voice_[i].pending = -1;
            }
    }
    const auto res = alloc_.noteOn(note);
    if (res.osc >= 0)
        assignNote(res.osc, note);
    if (!wasHeld)
        env_.gateOn(); // Legato: nur die erste gehaltene Note startet die Hüllkurve
    for (auto& l : lfo_)
        l.retrigger(); // wirkt nur bei gesetztem retrigger
    for (std::size_t i = 0; i < 2; ++i)
        if (params_.random[i].noteTrigger)
            random_[i].trigger();
}

void Engine::assignNote(int osc, int note)
{
    const auto oi = static_cast<std::size_t>(osc);
    if (applied_.osc[oi].mode != OscMode::Midi)
        return; // BOTH: die Tonhöhe folgt der Note am nächsten Rasterpunkt, Pegel konstant
    Voice& v = voice_[oi];
    if (v.gain <= 0.0f && !v.switching)
    {
        // Stummer Oszillator: Tonhöhe sofort, in 5 ms einblenden
        v.note = note;
        v.target = 1.0f;
        snapOscFreq(osc);
    }
    else if (v.note == note && !v.switching)
    {
        v.target = 1.0f;
    }
    else
    {
        // Stehlen (oder klingender Oszillator): 5 ms auf 0, Tonhöhe bei 0 wechseln, 5 ms einblenden
        v.pending = note;
        v.switching = true;
        v.target = 0.0f;
    }
}

void Engine::noteOff(int note, float releaseVelocity)
{
    if (note < 0 || note > 127)
        return;
    midi_.onNoteOff(note, std::isfinite(releaseVelocity) ? releaseVelocity : 0.0f);
    const auto ni = static_cast<std::size_t>(note);
    if (keyHeld_[ni])
    {
        keyHeld_[ni] = false;
        --keysHeld_;
    }
    const int osc = alloc_.noteOff(note);
    if (keysHeld_ == 0)
    {
        env_.gateOff(); // letzte Note: Release, die Voice-Gains bleiben bis zum Ende der Hüllkurve
        return;
    }
    if (osc >= 0 && applied_.osc[static_cast<std::size_t>(osc)].mode == OscMode::Midi)
    {
        // andere Noten klingen weiter: nur dieser Oszillator blendet in 5 ms aus
        Voice& v = voice_[static_cast<std::size_t>(osc)];
        v.target = 0.0f;
        v.switching = false;
    }
}

void Engine::allNotesOff()
{
    alloc_.allNotesOff();
    keyHeld_.fill(false);
    keysHeld_ = 0;
    env_.gateOff();
    // Ein Stehlen im Gange (Ducking, neue Tonhoehe wartet) wird abgebrochen: sonst blendet die gestohlene
    // Tonhoehe nach dem Ducking mitten in der Release-Fahne ein (Geisterton nach "All Notes Off"). Das
    // Voice-Gain ruht auf 0; alle uebrigen Stimmen behalten ihre Release-Fahne.
    for (auto& v : voice_)
        if (v.switching)
        {
            v.switching = false;
            v.pending = -1;
            v.target = 0.0f;
        }
}

void Engine::controlChange(int cc, float v) { midi_.onCc(cc, v); }
void Engine::pitchBend(float v) { midi_.onPitchBend(v); }
void Engine::aftertouch(float v) { midi_.onAftertouch(v); }
void Engine::startCcLearn(int slot) { midi_.startLearn(slot); }
void Engine::cancelCcLearn() { midi_.cancelLearn(); }
bool Engine::isCcLearning(int slot) const { return midi_.isLearning(slot); }
int Engine::ccAssignment(int slot) const { return midi_.ccAssignment(slot); }

// ---------------------------------------------------------------------------------------------
// Host-Zeit

double Engine::hostBpm() const
{
    const double b = blockHost_.bpm;
    if (blockHost_.valid && std::isfinite(b) && b > 0.0)
        return std::clamp(b, 1.0, 1000.0);
    return kDefaultBpm;
}

void Engine::beginBlockHostTime(const HostTime& host)
{
    blockHost_ = host;
    stopped_ = false;
    if (!host.valid || !std::isfinite(host.seconds) || !std::isfinite(host.ppqPosition))
    {
        // Ungültig: unverändert an die LFOs (die prüfen selbst), keine Fortschreibung
        anchorValid_ = false;
        haveLastBlock_ = false;
        return;
    }
    const bool bpmOk = std::isfinite(host.bpm) && host.bpm > 0.0;
    if (haveLastBlock_ && host.seconds == lastBlock_.seconds && host.ppqPosition == lastBlock_.ppqPosition)
        stopped_ = true; // Transport steht: Zeit innerhalb des Blocks halten
    lastBlock_ = host;
    haveLastBlock_ = true;
    if (stopped_)
    {
        anchorValid_ = false;
        return;
    }
    const double ppqRate = bpmOk ? host.bpm / 60.0 / sr_ : 0.0;
    bool keep = anchorValid_ && host.bpm == anchor_.bpm;
    if (keep)
    {
        const double k = static_cast<double>(sampleCounter_ - anchorSample_);
        const double predSec = anchor_.seconds + k / sr_;
        const double predPpq = anchor_.ppqPosition + k * ppqPerSample_;
        keep = std::abs(host.seconds - predSec) <= 0.5 / sr_
            && std::abs(host.ppqPosition - predPpq) <= 0.5 * ppqRate + 1e-12;
    }
    if (!keep)
    {
        anchor_ = host;
        anchorSample_ = sampleCounter_;
        anchorValid_ = true;
        ppqPerSample_ = ppqRate;
    }
}

HostTime Engine::hostTimeNow() const
{
    if (!anchorValid_)
        return blockHost_;
    const double k = static_cast<double>(sampleCounter_ - anchorSample_);
    HostTime h = anchor_;
    h.seconds = anchor_.seconds + k / sr_;
    h.ppqPosition = anchor_.ppqPosition + k * ppqPerSample_;
    return h;
}

// ---------------------------------------------------------------------------------------------
// Kontrollraster

float Engine::oscFreq(int i) const
{
    const auto si = static_cast<std::size_t>(i);
    const OscParams& o = applied_.osc[si];
    const float root = std::clamp(fin(params_.root, 48.0f), 0.0f, 127.0f);
    float note = root;
    // Pitch Bend ist fest auf MIDI- und BOTH-Oszillatoren verdrahtet (+-kPitchBendSemitones), AUTO bleibt
    // unberuehrt. Er gilt nur, solange der Oszillator eine Note spielt (wie die Note den festen Ton
    // ersetzt): MIDI ab der ersten Note (auch im Release, die Tonhoehe bleibt stehen), BOTH nur bei
    // gehaltener Note, ohne Note klingt der feste Ton unverbogen. Der Wert kommt aus dem geglaetteten
    // Pitch-Bend-Quellwert am 16-Sample-Raster und wird wie jede Tonhoehe zwischen den Rasterpunkten
    // interpoliert; bei neutralem Rad ist der Zusatz exakt 0 und der Klang bitgleich.
    float bendSemitones = 0.0f;
    const float bend = sources_[static_cast<std::size_t>(Source::PitchBend)] * kPitchBendSemitones;
    if (o.mode == OscMode::Midi)
    {
        if (voice_[si].note >= 0)
        {
            note = static_cast<float>(voice_[si].note); // bleibt im Release stehen
            bendSemitones = bend;
        }
    }
    else if (o.mode == OscMode::Both)
    {
        const int held = alloc_.noteFor(i);
        if (held >= 0)
        {
            note = static_cast<float>(held);
            bendSemitones = bend;
        }
    }
    const float semis = modulatedValue(oscTarget(i, 0), params_.osc[si].semitones, mod(oscTarget(i, 0)));
    const float cents = modulatedValue(oscTarget(i, 1), params_.osc[si].cents, mod(oscTarget(i, 1)));
    const float pitch = std::clamp(note + semis + cents * 0.01f + bendSemitones, kMinPitch, kMaxPitch);
    const float hz = 440.0f * std::exp2((pitch - 69.0f) / 12.0f);
    return std::min(hz, 0.49f * static_cast<float>(sr_));
}

void Engine::snapOscFreq(int i)
{
    OscState& s = oscState_[static_cast<std::size_t>(i)];
    s.freq0 = s.freq1 = oscFreq(i);
}

void Engine::setTargetMeter(Target t, float v)
{
    meter_.targetMod[static_cast<std::size_t>(t)] = v;
}

// Anzeigewerte der sechs Oszillator-Ziele (Level ohne Mute).
void Engine::publishOscTargets(int i)
{
    const auto si = static_cast<std::size_t>(i);
    const OscParams& o = params_.osc[si];
    setTargetMeter(oscTarget(i, 0), modulatedValue(oscTarget(i, 0), o.semitones, mod(oscTarget(i, 0))));
    setTargetMeter(oscTarget(i, 1), modulatedValue(oscTarget(i, 1), o.cents, mod(oscTarget(i, 1))));
    setTargetMeter(oscTarget(i, 2), modulatedValue(oscTarget(i, 2), clamp01(fin(o.level, 0.5f)), mod(oscTarget(i, 2))));
    setTargetMeter(oscTarget(i, 3), modulatedValue(oscTarget(i, 3), o.pan, mod(oscTarget(i, 3))));
    setTargetMeter(oscTarget(i, 4), modulatedValue(oscTarget(i, 4), o.phaseOffset, mod(oscTarget(i, 4))));
    setTargetMeter(oscTarget(i, 5), modulatedValue(oscTarget(i, 5), o.shape, mod(oscTarget(i, 5))));
}

void Engine::updateOscTargets()
{
    for (int i = 0; i < 4; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        const OscParams& o = params_.osc[si];
        OscState& s = oscState_[si];
        s.freq0 = s.freq1;
        s.gl0 = s.gl1;
        s.gr0 = s.gr1;
        s.shape0 = s.shape1;
        s.width0 = s.width1;

        s.freq1 = oscFreq(i);
        publishOscTargets(i);
        const float level = o.mute ? 0.0f : modulatedValue(oscTarget(i, 2), clamp01(fin(o.level, 0.5f)), mod(oscTarget(i, 2)));
        const float pan = modulatedValue(oscTarget(i, 3), o.pan, mod(oscTarget(i, 3)));
        const float angle = (pan + 1.0f) * 0.25f * kPi; // Equal Power wie mixChannels
        s.gl1 = level * std::cos(angle);
        s.gr1 = level * std::sin(angle);
        s.width1 = modulatedValue(oscTarget(i, 4), o.phaseOffset, mod(oscTarget(i, 4)));
        // Wave Shape verschiebt die Basis der festen Auswahl (Noise: Farbe = 1 + Versatz)
        const float shapeOffset = modulatedValue(oscTarget(i, 5), o.shape, mod(oscTarget(i, 5)));
        if (validWave(o.wave) && o.wave == Waveform::Noise)
            s.shape1 = clamp01(1.0f + shapeOffset);
        else
            s.shape1 = clamp01(wavePosition(validWave(o.wave) ? o.wave : Waveform::Sine) + shapeOffset);

        if (firstGrid_)
        {
            s.freq0 = s.freq1;
            s.gl0 = s.gl1;
            s.gr0 = s.gr1;
            s.shape0 = s.shape1;
            s.width0 = s.width1;
        }
    }
}

void Engine::updateEffects()
{
    const double bpm = hostBpm();

    const FilterParams& f = params_.filter;
    const std::array<float, 5> fp {
        modulatedValue(Target::FilterCutoff, f.cutoffHz, mod(Target::FilterCutoff)),
        modulatedValue(Target::FilterResonance, f.resonance, mod(Target::FilterResonance)),
        clamp01(fin(f.type, 0.0f)),
        modulatedValue(Target::FilterDrive, f.drive, mod(Target::FilterDrive)),
        modulatedValue(Target::FilterMix, f.mix, mod(Target::FilterMix)),
    };
    setTargetMeter(Target::FilterCutoff, fp[0]);
    setTargetMeter(Target::FilterResonance, fp[1]);
    setTargetMeter(Target::FilterDrive, fp[3]);
    setTargetMeter(Target::FilterMix, fp[4]);
    if (!sentValid_ || !sameArray(fp, sentFilter_))
    {
        fx_.filter().setParams(fp[0], fp[1], fp[2], fp[3], fp[4]);
        sentFilter_ = fp;
    }

    const TextureParams& t = params_.texture;
    const std::array<float, 7> tp {
        modulatedValue(Target::TextureSaturationAmount, t.saturation, mod(Target::TextureSaturationAmount)),
        modulatedValue(Target::TextureResonatorFrequency, t.resonatorFreqHz, mod(Target::TextureResonatorFrequency)),
        modulatedValue(Target::TextureResonatorFeedback, t.resonatorFeedback, mod(Target::TextureResonatorFeedback)),
        modulatedValue(Target::TextureBitDepth, t.bitDepth, mod(Target::TextureBitDepth)),
        modulatedValue(Target::TextureCrushRate, t.crushRate, mod(Target::TextureCrushRate)),
        modulatedValue(Target::TextureCrushMix, t.crushMix, mod(Target::TextureCrushMix)),
        modulatedValue(Target::TextureMix, t.mix, mod(Target::TextureMix)),
    };
    for (int k = 0; k < 7; ++k)
        setTargetMeter(static_cast<Target>(static_cast<int>(Target::TextureSaturationAmount) + k),
                       tp[static_cast<std::size_t>(k)]);
    if (!sentValid_ || !sameArray(tp, sentTexture_))
    {
        fx_.texture().setParams(tp[0], tp[1], tp[2], tp[3], tp[4], tp[5], tp[6]);
        sentTexture_ = tp;
    }

    const DelayParams& d = params_.delay;
    float baseTime = fin(d.timeSeconds, 0.5f);
    if (d.sync)
    {
        // Tempo Sync: Notenwert aus dem Host-Tempo (Rückfall 120 BPM), danach wie eine freie Zeit moduliert
        const double s = syncSeconds(d.division, bpm);
        if (std::isfinite(s) && s > 0.0)
            baseTime = static_cast<float>(std::min(s, static_cast<double>(TapeDelay::kMaxTimeSeconds)));
    }
    const std::array<float, 5> dp {
        modulatedValue(Target::DelayTime, baseTime, mod(Target::DelayTime)),
        modulatedValue(Target::DelayFeedback, d.feedback, mod(Target::DelayFeedback)),
        modulatedValue(Target::DelayFilter, d.tone, mod(Target::DelayFilter)),
        modulatedValue(Target::DelayModDepth, d.wow, mod(Target::DelayModDepth)),
        modulatedValue(Target::DelayWetDry, d.wetDry, mod(Target::DelayWetDry)),
    };
    setTargetMeter(Target::DelayTime, dp[0]);
    setTargetMeter(Target::DelayFeedback, dp[1]);
    setTargetMeter(Target::DelayWetDry, dp[4]);
    setTargetMeter(Target::DelayFilter, dp[2]);
    setTargetMeter(Target::DelayModDepth, dp[3]);
    if (!sentValid_ || !sameArray(dp, sentDelay_))
    {
        fx_.delay().setParams(dp[0], false, d.division, bpm, dp[1], dp[2], dp[3], dp[4]);
        sentDelay_ = dp;
    }

    const ReverbParams& rv = params_.reverb;
    const std::array<float, 4> rp {
        modulatedValue(Target::ReverbSize, rv.size, mod(Target::ReverbSize)),
        modulatedValue(Target::ReverbDecay, rv.decay, mod(Target::ReverbDecay)),
        modulatedValue(Target::ReverbDamping, rv.damping, mod(Target::ReverbDamping)),
        modulatedValue(Target::ReverbMix, rv.mix, mod(Target::ReverbMix)),
    };
    for (int k = 0; k < 4; ++k)
        setTargetMeter(static_cast<Target>(static_cast<int>(Target::ReverbSize) + k), rp[static_cast<std::size_t>(k)]);
    if (!sentValid_ || !sameArray(rp, sentReverb_))
    {
        fx_.space().setReverb(rp[0], rp[1], rp[2], rp[3]);
        sentReverb_ = rp;
    }

    const ShimmerParams& sh = params_.shimmer;
    const std::array<float, 6> sp {
        modulatedValue(Target::ShimmerAmount, sh.amount, mod(Target::ShimmerAmount)),
        modulatedValue(Target::ShimmerMix, sh.mix, mod(Target::ShimmerMix)),
        modulatedValue(Target::ShimmerFeedback, sh.feedback, mod(Target::ShimmerFeedback)),
        modulatedValue(Target::ShimmerPitchShift, sh.semitones, mod(Target::ShimmerPitchShift)),
        modulatedValue(Target::ShimmerDiffusion, sh.diffusion, mod(Target::ShimmerDiffusion)),
        modulatedValue(Target::ShimmerTone, sh.toneHz, mod(Target::ShimmerTone)),
    };
    for (int k = 0; k < 6; ++k)
        setTargetMeter(static_cast<Target>(static_cast<int>(Target::ShimmerAmount) + k), sp[static_cast<std::size_t>(k)]);
    if (!sentValid_ || !sameArray(sp, sentShimmer_))
    {
        fx_.space().setShimmer(sp[0], sp[1], sp[2], sp[3], sp[4], sp[5]);
        sentShimmer_ = sp;
    }

    const OutputParams& o = params_.output;
    const std::array<float, 3> op {
        modulatedValue(Target::OutputPan, o.pan, mod(Target::OutputPan)),
        modulatedValue(Target::OutputWidth, o.width, mod(Target::OutputWidth)),
        modulatedValue(Target::OutputVolume, o.volumeDb, mod(Target::OutputVolume)),
    };
    for (int k = 0; k < 3; ++k)
        setTargetMeter(static_cast<Target>(static_cast<int>(Target::OutputPan) + k), op[static_cast<std::size_t>(k)]);
    if (!sentValid_ || !sameArray(op, sentOutput_))
    {
        fx_.output().setParams(op[0], op[1], op[2]);
        sentOutput_ = op;
    }
    sentValid_ = true;
}

void Engine::controlUpdate()
{
    // Quellen: Werte des Samples am Rasterpunkt
    midi_.process(kGrid); // fester Schritt: die Glättung hängt nicht von der Blockgröße ab
    for (int i = 0; i < 4; ++i)
    {
        sources_[static_cast<std::size_t>(Source::Lfo1) + static_cast<std::size_t>(i)] = lfoVal_[static_cast<std::size_t>(i)];
        sources_[static_cast<std::size_t>(Source::Drift1) + static_cast<std::size_t>(i)] = driftVal_[static_cast<std::size_t>(i)];
    }
    sources_[static_cast<std::size_t>(Source::Random1)] = randomVal_[0];
    sources_[static_cast<std::size_t>(Source::Random2)] = randomVal_[1];
    sources_[static_cast<std::size_t>(Source::Envelope)] = envVal_;
    midi_.fill(sources_);

    mod_.fill(0.0f); // evaluate addiert
    matrix_.evaluate(sources_, mod_);
    for (float& v : mod_)
        if (!std::isfinite(v))
            v = 0.0f;

    updateOscTargets();
    pushModulatorParams(); // wirkt ab dem nächsten Sample
    updateEffects();

    for (std::size_t i = 0; i < 4; ++i)
    {
        meter_.lfo[i] = lfoVal_[i];
        meter_.drift[i] = driftVal_[i];
    }
    meter_.random[0] = randomVal_[0];
    meter_.random[1] = randomVal_[1];
    meter_.envelope = envVal_;
    for (int i = 0; i < 4; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        int n = -1;
        if (applied_.osc[si].mode == OscMode::Midi)
            n = voice_[si].note;
        else if (applied_.osc[si].mode == OscMode::Both)
            n = alloc_.noteFor(i);
        meter_.playedNote[i] = n > 0 ? n : 0;
    }
    firstGrid_ = false;
}

// ---------------------------------------------------------------------------------------------
// Pro Sample

void Engine::advanceModulators(const HostTime& ht)
{
    for (std::size_t i = 0; i < 4; ++i)
    {
        lfoVal_[i] = lfo_[i].process(ht);
        driftVal_[i] = drift_[i].process();
    }
    const double bpm = hostBpm();
    for (std::size_t i = 0; i < 2; ++i)
        randomVal_[i] = random_[i].process(bpm);

    // Sustain-Änderungen glätten (die Envelope selbst springt)
    const float sustain = clamp01(fin(params_.env.sustain, 0.7f));
    if (sustainSmoothed_ != sustain)
    {
        sustainSmoothed_ += sustainCoeff_ * (sustain - sustainSmoothed_);
        if (std::abs(sustain - sustainSmoothed_) < 1e-6f)
            sustainSmoothed_ = sustain;
        envSan_.sustain = sustainSmoothed_;
        env_.setParams(envSan_);
    }
    envVal_ = env_.process();

    for (std::size_t i = 0; i < 4; ++i)
    {
        Voice& v = voice_[i];
        if (v.gain < v.target)
            v.gain = std::min(v.gain + voiceStep_, v.target);
        else if (v.gain > v.target)
            v.gain = std::max(v.gain - voiceStep_, v.target);
        if (v.switching && v.gain <= 0.0f)
        {
            // Ducking beendet: Tonhöhe bei Pegel 0 wechseln, wieder einblenden
            v.note = v.pending;
            v.pending = -1;
            v.switching = false;
            v.target = 1.0f;
            snapOscFreq(static_cast<int>(i));
        }
    }
    if (keysHeld_ == 0 && !env_.active())
        for (auto& v : voice_)
        {
            // Release-Fahne vorbei: MIDI-Oszillatoren stumm
            v.gain = v.target = 0.0f;
            v.switching = false;
            v.pending = -1;
        }
}

void Engine::renderSample(float& outL, float& outR)
{
    const float t = static_cast<float>(gridPos_ + 1) / static_cast<float>(kGrid);
    float sumL = 0.0f, sumR = 0.0f;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const OscState& s = oscState_[i];
        float gl = s.gl0 + (s.gl1 - s.gl0) * t;
        float gr = s.gr0 + (s.gr1 - s.gr0) * t;
        if (applied_.osc[i].mode == OscMode::Midi)
        {
            const float g = envVal_ * voice_[i].gain; // MIDI: level x Envelope (x Voice-Gain)
            gl *= g;
            gr *= g;
        }
        if (gl == 0.0f && gr == 0.0f)
            continue; // stumm: Oszillator ruht
        const Waveform w = validWave(params_.osc[i].wave) ? params_.osc[i].wave : Waveform::Sine;
        osc_[i].setPhaseOffset((s.width0 + (s.width1 - s.width0) * t) * kMaxPhaseOffset);
        const Stereo o = osc_[i].process(w, s.shape0 + (s.shape1 - s.shape0) * t, s.freq0 + (s.freq1 - s.freq0) * t);
        sumL += o.l * gl;
        sumR += o.r * gr;
    }
    outL = sumL;
    outR = sumR;
}

void Engine::process(float* l, float* r, int n, const HostTime& host)
{
    if (n <= 0)
        return;
    if (!prepared_)
    {
        std::fill(l, l + n, 0.0f);
        std::fill(r, r + n, 0.0f);
        return;
    }
    beginBlockHostTime(host);

    int done = 0;
    while (done < n)
    {
        const int m = std::min(kGrid - gridPos_, n - done);
        for (int j = 0; j < m; ++j)
        {
            advanceModulators(hostTimeNow());
            if (gridPos_ == 0)
                controlUpdate();
            renderSample(l[done + j], r[done + j]);
            ++gridPos_;
            ++sampleCounter_;
        }
        // Effekte über genau diesen Rasterabschnitt: setParams lag am Rasterpunkt davor
        fx_.process(l + done, r + done, m);
        if (gridPos_ >= kGrid)
            gridPos_ = 0;
        done += m;
    }
    sanitizeOutput(l, r, n); // nach der Kette: der Limiter kann bei inf NaN liefern
}

} // namespace dd
