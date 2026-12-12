#include "tools/make_factory_bank/FactoryPresets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine/ModIds.h"
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ParameterLayout.h"
#include "plugin/presets/PresetValues.h"

namespace dd::factory {

namespace {

// ---------------------------------------------------------------------------------------------
// Baukasten: setzt Werte über das echte Parameterlayout (APVTS des Prozessors) und den PluginState.

// Sync-Stufe: Grundlänge 0 = 1/32, 1 = 1/16, 2 = 1/8, 3 = 1/4, 4 = 1/2, 5 = 1 Takt, 6 = 2, 7 = 4, 8 = 8 Takte;
// Variante 0 = normal, 1 = punktiert, 2 = Triole.
constexpr int div(int base, int variant = 0) { return base * 3 + variant; }
constexpr int k1_16 = 1, k1_8 = 2, k1_4 = 3, k1_2 = 4, kBar = 5, k2Bars = 6, k4Bars = 7, k8Bars = 8;

using S = Source;
using T = Target;

class Builder
{
public:
    Builder(juce::AudioProcessorValueTreeState& apvts, std::uint32_t seed) : apvts_(apvts) { state_.seed = seed; }

    void set(const juce::String& id, float value)
    {
        auto* p = apvts_.getParameter(id);
        if (p == nullptr)
            throw std::runtime_error(("unknown parameter id: " + id).toStdString());
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }
    void flag(const juce::String& id, bool on) { set(id, on ? 1.0f : 0.0f); }

    void root(float note) { set("dd.global.root", note); }

    // Oszillator n = 1..4. level 0..1, pan -1..1, width 0..1, shape -1..1 (Noise: Farbe).
    void osc(int n, Waveform wave, OscMode mode, float semitones, float cents, float level, float pan = 0.0f,
             float width = 0.0f, float shape = 0.0f)
    {
        const juce::String id = "dd.osc" + juce::String(n) + ".";
        set(id + "wave", static_cast<float>(wave));
        set(id + "mode", static_cast<float>(mode));
        set(id + "semitones", semitones);
        set(id + "cents", cents);
        set(id + "level", level);
        set(id + "pan", pan);
        set(id + "width", width);
        set(id + "shape", shape);
    }

    void env(float attack, float hold, float decay, float sustain, float release)
    {
        set("dd.env.attack", attack);
        set("dd.env.hold", hold);
        set("dd.env.decay", decay);
        set("dd.env.sustain", sustain);
        set("dd.env.release", release);
    }

    // LFO n = 1..4 mit freier Rate. Die drei Drift-Regler (Relative Randomness) 0..1.
    void lfo(int n, LfoShape shape, float rateHz, float depth = 1.0f, float phase = 0.0f, float rateDrift = 0.0f,
             float depthDrift = 0.0f, float shapeDrift = 0.0f)
    {
        lfoCommon(n, shape, depth, phase, rateDrift, depthDrift, shapeDrift);
        set("dd.lfo" + juce::String(n) + ".rate", rateHz);
        flag("dd.lfo" + juce::String(n) + ".sync", false);
    }
    // LFO n mit Tempo Sync (Sync-Stufe div(..)), optional an den Host gebunden.
    void lfoSync(int n, LfoShape shape, int division, bool hostLock, float depth = 1.0f, float phase = 0.0f,
                 float rateDrift = 0.0f, float depthDrift = 0.0f, float shapeDrift = 0.0f)
    {
        lfoCommon(n, shape, depth, phase, rateDrift, depthDrift, shapeDrift);
        flag("dd.lfo" + juce::String(n) + ".sync", true);
        set("dd.lfo" + juce::String(n) + ".division", static_cast<float>(division));
        flag("dd.lfo" + juce::String(n) + ".hostLock", hostLock);
    }

    void drift(int n, float rateHz, float range, float smoothing)
    {
        const juce::String id = "dd.drift" + juce::String(n) + ".";
        set(id + "rate", rateHz);
        set(id + "range", range);
        set(id + "smoothing", smoothing);
    }

    // Random n = 1..2: Sample & Hold (slew = false) oder geglättet.
    void random(int n, bool slew, float rateHz, float slewTime = 0.1f)
    {
        const juce::String id = "dd.random" + juce::String(n) + ".";
        set(id + "mode", slew ? 1.0f : 0.0f);
        set(id + "rate", rateHz);
        set(id + "slewTime", slewTime);
        flag(id + "sync", false);
    }
    void randomSync(int n, bool slew, int division, float slewTime = 0.1f)
    {
        const juce::String id = "dd.random" + juce::String(n) + ".";
        set(id + "mode", slew ? 1.0f : 0.0f);
        flag(id + "sync", true);
        set(id + "division", static_cast<float>(division));
        set(id + "slewTime", slewTime);
    }

    // type 0 = Tiefpass, 0,5 = Bandpass, 1 = Hochpass.
    void filter(float cutoffHz, float resonance, float type = 0.0f, float drive = 0.0f, float mix = 1.0f)
    {
        set("dd.filter.cutoff", cutoffHz);
        set("dd.filter.resonance", resonance);
        set("dd.filter.type", type);
        set("dd.filter.drive", drive);
        set("dd.filter.mix", mix);
    }

    void texture(float saturation, float resonatorHz, float resonatorFeedback, float bitDepth, float crushRate,
                 float crushMix, float mix = 1.0f)
    {
        set("dd.texture.saturation", saturation);
        set("dd.texture.resonatorFreq", resonatorHz);
        set("dd.texture.resonatorFeedback", resonatorFeedback);
        set("dd.texture.bitDepth", bitDepth);
        set("dd.texture.crushRate", crushRate);
        set("dd.texture.crushMix", crushMix);
        set("dd.texture.mix", mix);
    }

    void delay(float seconds, float feedback, float tone, float wow, float mix)
    {
        flag("dd.delay.sync", false);
        set("dd.delay.time", seconds);
        set("dd.delay.feedback", feedback);
        set("dd.delay.tone", tone);
        set("dd.delay.wow", wow);
        set("dd.delay.mix", mix);
    }
    void delaySync(int division, float feedback, float tone, float wow, float mix)
    {
        flag("dd.delay.sync", true);
        set("dd.delay.division", static_cast<float>(division));
        set("dd.delay.feedback", feedback);
        set("dd.delay.tone", tone);
        set("dd.delay.wow", wow);
        set("dd.delay.mix", mix);
    }

    void reverb(float size, float decaySeconds, float damping, float mix, bool freeze = false)
    {
        set("dd.reverb.size", size);
        set("dd.reverb.decay", decaySeconds);
        set("dd.reverb.damping", damping);
        set("dd.reverb.mix", mix);
        flag("dd.reverb.freeze", freeze);
    }

    void shimmer(float amount, float mix, float feedback, float semitones, float diffusion, float toneHz)
    {
        set("dd.shimmer.amount", amount);
        set("dd.shimmer.mix", mix);
        set("dd.shimmer.feedback", feedback);
        set("dd.shimmer.pitch", semitones);
        set("dd.shimmer.diffusion", diffusion);
        set("dd.shimmer.tone", toneHz);
    }

    void output(float volumeDb, float pan = 0.0f, float width = 1.0f)
    {
        set("dd.output.volume", volumeDb);
        set("dd.output.pan", pan);
        set("dd.output.width", width);
    }

    void order(FxBlock a, FxBlock b, FxBlock c, FxBlock d) { state_.order = {a, b, c, d}; }
    void bypass(FxBlock block) { state_.bypass[static_cast<std::size_t>(block)] = true; }

    // Slot 0..31 (Gruppe = Slot / 8). Slot 0..7: der Amount ist ein Host-Parameter (Tab A).
    void slot(int i, Source source, Target target, float amount, Source amountMod = Source::None,
              bool bipolar = false)
    {
        state_.slots[static_cast<std::size_t>(i)] = {true, source, target, amount, amountMod, bipolar};
        if (i < kNumAutomatableSlots)
            set(slotAmountId(i), amount);
    }
    void groupName(int g, const juce::String& name) { state_.groupNames[static_cast<std::size_t>(g)] = name; }
    void groupOff(int g) { state_.groupOn[static_cast<std::size_t>(g)] = false; }
    void cc(int ccSlot, int number) { state_.ccAssignments[static_cast<std::size_t>(ccSlot)] = number; }

    const PluginState& state() const { return state_; }

private:
    void lfoCommon(int n, LfoShape shape, float depth, float phase, float rateDrift, float depthDrift,
                   float shapeDrift)
    {
        const juce::String id = "dd.lfo" + juce::String(n) + ".";
        set(id + "shape", static_cast<float>(shape));
        set(id + "depth", depth);
        set(id + "phase", phase);
        set(id + "rateDrift", rateDrift);
        set(id + "depthDrift", depthDrift);
        set(id + "shapeDrift", shapeDrift);
    }

    juce::AudioProcessorValueTreeState& apvts_;
    PluginState state_{};
};

constexpr auto Sine = Waveform::Sine;
constexpr auto Tri = Waveform::Triangle;
constexpr auto Saw = Waveform::Saw;
constexpr auto Sqr = Waveform::Square;
constexpr auto Noi = Waveform::Noise;
constexpr auto Auto = OscMode::Auto;
constexpr auto Midi = OscMode::Midi;
constexpr auto Both = OscMode::Both;

// ---------------------------------------------------------------------------------------------
// Die 24 Presets. Gruppen der Matrix: Slot 0..7 = A, 8..15 = B, 16..23 = C, 24..31 = D.

using Define = void (*)(Builder&);

// --- Atmospheres ---

void frozenHorizon(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.24f, -0.3f, 0.6f);
    b.osc(2, Saw, Auto, 7, -7, 0.2f, 0.3f, 0.6f);
    b.osc(3, Sine, Both, -12, 0, 0.3f, 0.0f, 0.2f);
    b.osc(4, Tri, Midi, 12, 0, 0.3f, 0.0f, 0.3f);
    b.env(2.5f, 0.0f, 1.0f, 0.8f, 6.0f);
    b.lfo(1, LfoShape::Sine, 0.05f, 1.0f, 0.0f, 0.4f, 0.5f, 0.3f);
    b.lfo(2, LfoShape::Triangle, 0.03f, 1.0f, 0.25f, 0.3f, 0.3f, 0.5f);
    b.drift(1, 0.05f, 0.6f, 0.5f);
    b.drift(2, 0.04f, 0.6f, 0.5f);
    b.filter(1400.0f, 0.15f);
    b.texture(0.1f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delay(0.75f, 0.55f, 0.4f, 0.2f, 0.3f);
    b.reverb(0.9f, 35.0f, 0.5f, 0.5f);
    b.shimmer(0.6f, 0.25f, 0.5f, 12.0f, 0.8f, 5000.0f);
    b.output(-6.0f);
    // A "Drift": Oszillatoren schweben gegeneinander
    b.slot(0, S::Drift1, T::Osc1FineTune, 0.12f);
    b.slot(1, S::Drift2, T::Osc2FineTune, -0.15f);
    b.slot(2, S::Lfo1, T::FilterCutoff, 0.18f);
    b.slot(3, S::Lfo2, T::Osc1Pan, 0.25f);
    b.groupName(0, "Drift");
    // B "Space"
    b.slot(8, S::Lfo1, T::ShimmerMix, 0.15f);
    b.slot(9, S::Lfo2, T::ReverbDamping, 0.2f);
    b.groupName(1, "Space");
    // C "Perform": Velocity, Mod Wheel, Aftertouch, CC
    b.slot(16, S::Velocity, T::FilterCutoff, 0.3f);
    b.slot(17, S::ModWheel, T::ShimmerMix, 0.3f);
    b.slot(18, S::Aftertouch, T::ReverbMix, 0.2f);
    b.slot(19, S::Cc1, T::FilterCutoff, 0.4f, S::ModWheel);
    b.cc(0, 74);
    b.groupName(2, "Perform");
}

void endlessFog(Builder& b)
{
    b.osc(1, Noi, Auto, 0, 0, 0.2f, -0.2f, 0.0f, -0.6f);
    b.osc(2, Sine, Auto, -12, 0, 0.3f, 0.2f, 0.4f);
    b.osc(3, Tri, Auto, 7, 4, 0.18f, 0.0f, 0.5f);
    b.osc(4, Sine, Both, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(1.5f, 0.0f, 0.5f, 0.9f, 5.0f);
    b.lfo(1, LfoShape::Triangle, 0.02f, 1.0f, 0.0f, 0.5f, 0.5f, 0.5f);
    b.lfo(2, LfoShape::Sine, 0.07f, 1.0f, 0.5f, 0.3f, 0.4f, 0.3f);
    b.drift(1, 0.04f, 0.5f, 0.6f);
    b.drift(2, 0.03f, 0.5f, 0.6f);
    b.random(1, true, 0.2f, 2.0f);
    b.random(2, false, 0.08f);
    b.filter(900.0f, 0.25f);
    b.texture(0.2f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delay(0.9f, 0.5f, 0.35f, 0.25f, 0.25f);
    b.reverb(0.8f, 18.0f, 0.6f, 0.55f);
    b.shimmer(0.5f, 0.1f, 0.5f, 12.0f, 0.8f, 4000.0f);
    b.order(FxBlock::Texture, FxBlock::Filter, FxBlock::Space, FxBlock::Delay);
    b.output(-10.0f);
    b.slot(0, S::Drift1, T::Osc2FineTune, 0.1f);
    b.slot(1, S::Drift2, T::Osc3FineTune, -0.12f);
    b.slot(2, S::Lfo1, T::FilterCutoff, 0.25f);
    b.slot(3, S::Lfo2, T::Osc1Level, 0.2f);
    b.groupName(0, "Drift");
    b.slot(8, S::Random1, T::ReverbSize, 0.15f);
    b.slot(9, S::Random2, T::DelayWetDry, 0.1f);
    b.slot(10, S::Random1, T::FilterCutoff, 0.15f);
    b.groupName(1, "Space");
    b.slot(16, S::ModWheel, T::FilterCutoff, 0.5f);
    b.slot(17, S::Aftertouch, T::ReverbMix, 0.2f);
    b.slot(18, S::PitchBend, T::FilterCutoff, 0.12f); // der Pitch-Bend selbst ist fest auf MIDI/BOTH-Oszillatoren verdrahtet
    b.groupName(2, "Perform");
}

void arcticSleep(Builder& b)
{
    b.osc(1, Sine, Auto, 12, 0, 0.26f, -0.4f, 0.5f);
    b.osc(2, Tri, Auto, 19, 5, 0.18f, 0.4f, 0.5f);
    b.osc(3, Sine, Both, 0, 0, 0.28f, 0.0f, 0.2f);
    b.osc(4, Sine, Midi, 24, 0, 0.15f, 0.0f, 0.3f);
    b.env(3.0f, 0.0f, 1.0f, 0.8f, 7.0f);
    b.lfo(1, LfoShape::Sine, 0.04f, 1.0f, 0.0f, 0.4f, 0.6f, 0.2f);
    b.lfo(2, LfoShape::Triangle, 0.06f, 1.0f, 0.0f, 0.3f, 0.3f, 0.6f);
    b.drift(1, 0.05f, 0.7f, 0.5f);
    b.drift(3, 0.06f, 0.5f, 0.5f);
    b.random(1, true, 0.15f, 3.0f);
    b.filter(6000.0f, 0.1f);
    b.delaySync(div(k1_4, 1), 0.45f, 0.6f, 0.15f, 0.2f);
    b.reverb(0.85f, 20.0f, 0.2f, 0.35f);
    b.shimmer(0.7f, 0.4f, 0.6f, 12.0f, 0.8f, 8000.0f);
    b.order(FxBlock::Filter, FxBlock::Delay, FxBlock::Texture, FxBlock::Space);
    b.output(-5.0f);
    b.slot(0, S::Drift1, T::Osc2FineTune, 0.2f);
    b.slot(1, S::Drift3, T::Osc3FineTune, 0.1f);
    b.slot(2, S::Lfo1, T::ShimmerMix, 0.2f);
    b.slot(3, S::Lfo2, T::Osc1Pan, 0.4f);
    b.slot(4, S::Lfo2, T::Osc2Pan, -0.4f);
    b.groupName(0, "Drift");
    b.slot(8, S::Random1, T::ReverbMix, 0.1f);
    b.slot(9, S::Lfo1, T::ShimmerTone, 0.15f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::ShimmerMix, 0.2f);
    b.slot(17, S::ModWheel, T::FilterCutoff, 0.4f);
    b.slot(18, S::Envelope, T::Osc4Pan, 0.3f);
    b.groupName(2, "Perform");
}

void glassMeadow(Builder& b)
{
    b.osc(1, Tri, Auto, 0, 0, 0.26f, -0.3f, 0.4f);
    b.osc(2, Sqr, Auto, 12, 0, 0.07f, 0.3f, 0.3f, -0.3f);
    b.osc(3, Sine, Auto, 19, 0, 0.2f, 0.0f, 0.5f);
    b.osc(4, Saw, Midi, -12, 0, 0.3f, 0.0f, 0.2f);
    b.env(0.8f, 0.0f, 0.6f, 0.8f, 3.0f);
    b.lfo(1, LfoShape::Sine, 0.11f, 1.0f, 0.0f, 0.5f, 0.4f, 0.5f);
    b.lfo(2, LfoShape::Triangle, 0.17f, 1.0f, 0.0f, 0.4f, 0.3f, 0.3f);
    b.lfo(3, LfoShape::Sine, 0.05f, 1.0f, 0.0f, 0.3f, 0.3f, 0.3f);
    b.drift(1, 0.07f, 0.6f, 0.4f);
    b.drift(2, 0.06f, 0.6f, 0.4f);
    b.filter(3200.0f, 0.35f);
    b.texture(0.0f, 523.0f, 0.7f, 16.0f, 1.0f, 0.0f, 0.5f);
    b.delay(0.6f, 0.4f, 0.5f, 0.2f, 0.2f);
    b.reverb(0.7f, 8.0f, 0.3f, 0.4f);
    b.shimmer(0.5f, 0.2f, 0.5f, 12.0f, 0.7f, 6000.0f);
    b.order(FxBlock::Filter, FxBlock::Texture, FxBlock::Space, FxBlock::Delay);
    b.output(1.0f);
    b.slot(0, S::Drift1, T::Osc1FineTune, 0.1f);
    b.slot(1, S::Drift2, T::Osc3FineTune, 0.12f);
    b.slot(2, S::Lfo1, T::FilterCutoff, 0.25f);
    b.slot(3, S::Lfo2, T::Osc3Pan, 0.5f);
    b.groupName(0, "Drift");
    b.slot(8, S::Lfo3, T::TextureResonatorFrequency, 0.15f);
    b.slot(9, S::Lfo2, T::ShimmerMix, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::FilterCutoff, 0.3f);
    b.slot(17, S::ModWheel, T::TextureMix, 0.4f, S::None, false);
    b.slot(18, S::Envelope, T::FilterCutoff, 0.2f);
    b.groupName(2, "Perform");
}

// --- Drones ---

void deepReactor(Builder& b)
{
    b.root(36.0f);
    b.osc(1, Saw, Auto, 0, 0, 0.3f, -0.2f, 0.4f);
    b.osc(2, Saw, Auto, 0, 8, 0.3f, 0.2f, 0.4f);
    b.osc(3, Sqr, Auto, 7, 0, 0.1f, 0.0f, 0.3f, -0.4f);
    b.osc(4, Sine, Both, -12, 0, 0.3f, 0.0f, 0.0f);
    b.env(1.0f, 0.0f, 0.5f, 0.9f, 4.0f);
    b.lfo(1, LfoShape::Sine, 0.03f, 1.0f, 0.0f, 0.4f, 0.5f, 0.3f);
    b.lfo(2, LfoShape::Triangle, 0.08f, 1.0f, 0.0f, 0.6f, 0.6f, 0.5f);
    b.drift(1, 0.04f, 0.5f, 0.5f);
    b.drift(2, 0.05f, 0.5f, 0.5f);
    b.random(1, true, 0.1f, 2.0f);
    b.filter(220.0f, 0.3f, 0.0f, 0.2f);
    b.texture(0.45f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delay(1.3f, 0.4f, 0.3f, 0.2f, 0.15f);
    b.reverb(0.9f, 25.0f, 0.7f, 0.35f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 3000.0f);
    b.order(FxBlock::Texture, FxBlock::Filter, FxBlock::Delay, FxBlock::Space);
    b.output(-15.0f);
    b.slot(0, S::Drift1, T::Osc1FineTune, 0.08f);
    b.slot(1, S::Drift2, T::Osc2FineTune, -0.1f);
    b.slot(2, S::Lfo1, T::FilterCutoff, 0.35f);
    b.slot(3, S::Lfo2, T::TextureSaturationAmount, 0.2f);
    b.groupName(0, "Drift");
    b.slot(8, S::Random1, T::ReverbMix, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::ModWheel, T::FilterCutoff, 0.5f);
    b.slot(17, S::Velocity, T::FilterDrive, 0.3f);
    b.groupName(2, "Perform");
}

void blackResonance(Builder& b)
{
    b.root(36.0f);
    b.osc(1, Noi, Auto, 0, 0, 0.8f, -0.2f, 0.0f, -0.8f);
    b.osc(2, Saw, Auto, 0, 0, 0.6f, 0.2f, 0.5f);
    b.osc(3, Sine, Both, -12, 0, 0.6f, 0.0f, 0.0f);
    b.osc(4, Saw, Midi, 0, 0, 0.25f, 0.0f, 0.3f);
    b.env(0.5f, 0.0f, 0.5f, 0.9f, 3.0f);
    b.lfo(1, LfoShape::Sine, 0.02f, 1.0f, 0.0f, 0.5f, 0.5f, 0.4f);
    b.drift(1, 0.03f, 0.5f, 0.5f);
    b.drift(2, 0.04f, 0.5f, 0.5f);
    b.random(1, true, 0.15f, 2.0f);
    b.filter(400.0f, 0.5f, 0.5f);
    b.texture(0.25f, 110.0f, 0.93f, 16.0f, 1.0f, 0.0f);
    b.delay(1.1f, 0.5f, 0.3f, 0.2f, 0.15f);
    b.reverb(0.95f, 30.0f, 0.75f, 0.45f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 3000.0f);
    b.order(FxBlock::Texture, FxBlock::Space, FxBlock::Filter, FxBlock::Delay);
    b.output(8.0f);
    b.slot(0, S::Lfo1, T::TextureResonatorFrequency, 0.05f);
    b.slot(1, S::Drift1, T::TextureResonatorFeedback, 0.03f);
    b.slot(2, S::Drift2, T::Osc2FineTune, 0.15f);
    b.groupName(0, "Drift");
    b.slot(8, S::Random1, T::FilterCutoff, 0.2f);
    b.slot(9, S::Lfo1, T::ReverbMix, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::ModWheel, T::TextureResonatorFeedback, 0.04f);
    b.slot(17, S::Velocity, T::FilterCutoff, 0.3f);
    b.groupName(2, "Perform");
}

void ironLung(Builder& b)
{
    b.root(36.0f);
    b.osc(1, Saw, Auto, 0, 0, 0.3f, -0.3f, 0.3f);
    b.osc(2, Sqr, Auto, 7, 3, 0.15f, 0.3f, 0.3f, -0.3f);
    b.osc(3, Saw, Both, -12, 0, 0.3f, 0.0f, 0.0f);
    b.osc(4, Saw, Midi, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.6f, 0.0f, 0.4f, 0.9f, 3.0f);
    b.lfo(1, LfoShape::Sine, 0.13f, 1.0f, 0.0f, 0.3f, 0.4f, 0.3f);
    b.lfo(2, LfoShape::Sine, 0.13f, 1.0f, 0.5f, 0.3f, 0.4f, 0.3f);
    b.drift(1, 0.05f, 0.4f, 0.5f);
    b.filter(500.0f, 0.45f, 0.0f, 0.4f);
    b.texture(0.5f, 1000.0f, 0.0f, 10.0f, 1.0f, 0.15f);
    b.delay(0.46f, 0.6f, 0.3f, 0.3f, 0.3f);
    b.reverb(0.6f, 6.0f, 0.6f, 0.2f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 3000.0f);
    b.order(FxBlock::Filter, FxBlock::Texture, FxBlock::Delay, FxBlock::Space);
    b.bypass(FxBlock::Space);
    b.output(-11.0f);
    b.slot(0, S::Lfo1, T::FilterCutoff, 0.4f);
    b.slot(1, S::Lfo1, T::Osc2Level, 0.15f);
    b.slot(2, S::Lfo2, T::Osc1Level, 0.15f);
    b.slot(3, S::Drift1, T::Osc1FineTune, 0.1f);
    b.groupName(0, "Breath");
    b.slot(8, S::Lfo2, T::DelayFeedback, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::FilterDrive, 0.3f);
    b.slot(17, S::ModWheel, T::TextureSaturationAmount, 0.3f);
    b.slot(18, S::Aftertouch, T::FilterCutoff, 0.3f);
    b.groupName(2, "Perform");
}

void tectonicHymn(Builder& b)
{
    b.root(36.0f);
    b.osc(1, Saw, Auto, 0, 0, 0.2f, -0.3f, 0.5f);
    b.osc(2, Tri, Auto, 7, 0, 0.24f, 0.3f, 0.5f);
    b.osc(3, Sine, Both, 12, 0, 0.26f, 0.0f, 0.3f);
    b.osc(4, Tri, Midi, 0, 0, 0.28f, 0.0f, 0.4f);
    b.env(2.0f, 0.0f, 1.0f, 0.85f, 8.0f);
    b.lfo(1, LfoShape::Sine, 0.015f, 1.0f, 0.0f, 0.5f, 0.5f, 0.4f);
    b.lfo(2, LfoShape::SawDown, 0.02f, 1.0f, 0.0f, 0.4f, 0.4f, 0.0f);
    b.drift(1, 0.03f, 0.5f, 0.5f);
    b.drift(2, 0.04f, 0.5f, 0.5f);
    b.drift(3, 0.05f, 0.5f, 0.5f);
    b.drift(4, 0.035f, 0.5f, 0.5f);
    b.filter(1100.0f, 0.2f);
    b.texture(0.15f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delay(1.4f, 0.5f, 0.4f, 0.2f, 0.2f);
    b.reverb(1.0f, 40.0f, 0.5f, 0.55f);
    b.shimmer(0.5f, 0.2f, 0.5f, 12.0f, 0.8f, 5000.0f);
    b.output(-6.0f);
    b.slot(0, S::Drift1, T::Osc1FineTune, 0.12f);
    b.slot(1, S::Drift2, T::Osc2FineTune, 0.12f);
    b.slot(2, S::Drift3, T::Osc3FineTune, 0.12f);
    b.slot(3, S::Drift4, T::Osc4FineTune, 0.12f);
    b.slot(4, S::Lfo1, T::FilterCutoff, 0.4f);
    b.groupName(0, "Drift");
    b.slot(8, S::Lfo2, T::ShimmerMix, 0.1f);
    b.slot(9, S::Lfo1, T::ReverbDecay, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::FilterCutoff, 0.3f);
    b.slot(17, S::ModWheel, T::ShimmerMix, 0.3f);
    b.groupName(2, "Perform");
}

// --- Dub Atmospheres ---

void echoClouds(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.22f, -0.3f, 0.4f);
    b.osc(2, Sqr, Auto, 7, 0, 0.08f, 0.3f, 0.3f, -0.3f);
    b.osc(3, Tri, Both, -12, 0, 0.28f, 0.0f, 0.2f);
    b.osc(4, Saw, Midi, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.4f, 0.0f, 0.5f, 0.8f, 2.5f);
    b.lfo(1, LfoShape::Sine, 0.08f, 1.0f, 0.0f, 0.4f, 0.5f, 0.3f);
    b.lfo(2, LfoShape::Triangle, 0.05f, 1.0f, 0.0f, 0.5f, 0.3f, 0.5f);
    b.drift(1, 0.06f, 0.5f, 0.5f);
    b.random(1, false, 1.0f);
    b.random(2, true, 0.3f, 1.5f);
    b.randomSync(1, false, div(k1_2));
    b.filter(1200.0f, 0.2f);
    b.delaySync(div(k1_4, 1), 0.72f, 0.45f, 0.35f, 0.5f);
    b.reverb(0.7f, 8.0f, 0.5f, 0.3f);
    b.shimmer(0.4f, 0.1f, 0.5f, 12.0f, 0.7f, 4000.0f);
    b.output(-7.0f);
    b.slot(0, S::Lfo1, T::DelayFilter, 0.25f);
    b.slot(1, S::Lfo2, T::FilterCutoff, 0.3f);
    b.slot(2, S::Drift1, T::Osc1FineTune, 0.1f);
    b.groupName(0, "Drift");
    b.slot(8, S::Random1, T::DelayWetDry, 0.15f);
    b.slot(9, S::Random2, T::ReverbMix, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::ModWheel, T::DelayFeedback, 0.15f);
    b.slot(17, S::Velocity, T::DelayWetDry, 0.2f);
    b.slot(18, S::Aftertouch, T::ReverbMix, 0.2f);
    b.groupName(2, "Perform");
}

void dubNebula(Builder& b)
{
    b.osc(1, Noi, Auto, 0, 0, 0.1f, -0.3f, 0.0f, -0.5f);
    b.osc(2, Saw, Auto, -12, 0, 0.24f, 0.3f, 0.4f);
    b.osc(3, Tri, Both, 0, 0, 0.26f, 0.0f, 0.3f);
    b.osc(4, Saw, Midi, -12, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.5f, 0.0f, 0.5f, 0.8f, 3.0f);
    b.lfo(1, LfoShape::Triangle, 0.21f, 1.0f, 0.0f, 0.5f, 0.3f, 0.3f);
    b.lfo(2, LfoShape::Sine, 0.037f, 1.0f, 0.0f, 0.4f, 0.5f, 0.4f);
    b.drift(1, 0.05f, 0.5f, 0.5f);
    b.random(1, true, 0.25f, 1.0f);
    b.random(2, false, 0.3f);
    b.filter(700.0f, 0.35f, 0.0f, 0.2f);
    b.texture(0.2f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delay(0.62f, 0.8f, 0.35f, 0.5f, 0.45f);
    b.reverb(0.8f, 12.0f, 0.7f, 0.35f);
    b.shimmer(0.4f, 0.2f, 0.5f, 12.0f, 0.7f, 3500.0f);
    b.order(FxBlock::Delay, FxBlock::Filter, FxBlock::Space, FxBlock::Texture);
    b.output(-8.0f);
    b.slot(0, S::Lfo1, T::DelayTime, 0.04f);
    b.slot(1, S::Lfo2, T::FilterCutoff, 0.35f);
    b.slot(2, S::Drift1, T::Osc2FineTune, 0.1f);
    b.groupName(0, "Tape");
    b.slot(8, S::Random1, T::DelayFeedback, 0.1f);
    b.slot(9, S::Random2, T::ReverbMix, 0.1f);
    b.slot(10, S::Random2, T::DelayWetDry, 0.08f);
    b.groupName(1, "Space");
    b.slot(16, S::ModWheel, T::DelayFeedback, 0.12f);
    b.slot(17, S::Velocity, T::FilterCutoff, 0.3f);
    b.groupName(2, "Perform");
}

void feedbackRain(Builder& b)
{
    b.osc(1, Tri, Auto, 12, 0, 0.2f, -0.4f, 0.3f);
    b.osc(2, Sine, Auto, 19, 0, 0.2f, 0.4f, 0.3f);
    b.osc(3, Sqr, Both, 0, 0, 0.08f, 0.0f, 0.2f, -0.2f);
    b.osc(4, Saw, Midi, 0, 0, 0.2f, 0.0f, 0.2f);
    b.env(0.3f, 0.0f, 0.4f, 0.7f, 2.0f);
    b.lfo(1, LfoShape::Sine, 0.12f, 1.0f, 0.0f, 0.3f, 0.4f, 0.3f);
    b.randomSync(1, false, div(k1_8));
    b.random(2, false, 3.0f);
    b.filter(5000.0f, 0.15f);
    b.texture(0.1f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delaySync(div(k1_8), 0.9f, 0.8f, 0.15f, 0.55f);
    b.reverb(0.6f, 6.0f, 0.4f, 0.3f);
    b.shimmer(0.4f, 0.15f, 0.5f, 12.0f, 0.7f, 6000.0f);
    b.order(FxBlock::Texture, FxBlock::Delay, FxBlock::Filter, FxBlock::Space);
    b.output(-5.0f);
    b.slot(0, S::Random1, T::Osc1Level, 0.2f);
    b.slot(1, S::Random2, T::Osc2Pitch, 0.125f);
    b.slot(2, S::Lfo1, T::FilterCutoff, 0.2f);
    b.groupName(0, "Rain");
    b.slot(8, S::Random1, T::DelayFeedback, 0.05f);
    b.slot(9, S::Lfo1, T::DelayFilter, 0.15f);
    b.groupName(1, "Tape");
    b.slot(16, S::ModWheel, T::DelayWetDry, 0.2f);
    b.slot(17, S::Velocity, T::DelayFeedback, 0.05f);
    b.groupName(2, "Perform");
}

void tapeLagoon(Builder& b)
{
    b.osc(1, Tri, Auto, -12, 0, 0.32f, -0.3f, 0.4f);
    b.osc(2, Sine, Auto, 0, -5, 0.24f, 0.3f, 0.4f);
    b.osc(3, Saw, Auto, 7, 0, 0.08f, 0.0f, 0.2f);
    b.osc(4, Sine, Midi, 0, 0, 0.3f, 0.0f, 0.2f);
    b.env(0.5f, 0.0f, 0.5f, 0.8f, 3.0f);
    b.lfo(1, LfoShape::Sine, 0.09f, 1.0f, 0.0f, 0.4f, 0.4f, 0.3f);
    b.lfo(2, LfoShape::Triangle, 0.31f, 1.0f, 0.0f, 0.5f, 0.4f, 0.4f);
    b.drift(1, 0.05f, 0.5f, 0.5f);
    b.drift(2, 0.04f, 0.5f, 0.5f);
    b.filter(900.0f, 0.2f);
    b.texture(0.35f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delay(0.43f, 0.6f, 0.3f, 0.7f, 0.4f);
    b.reverb(0.6f, 5.0f, 0.6f, 0.3f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 3000.0f);
    b.order(FxBlock::Texture, FxBlock::Delay, FxBlock::Filter, FxBlock::Space);
    b.output(-14.0f);
    b.slot(0, S::Lfo1, T::FilterCutoff, 0.25f);
    b.slot(1, S::Drift1, T::Osc1FineTune, 0.1f);
    b.slot(2, S::Drift2, T::Osc2FineTune, -0.1f);
    b.groupName(0, "Drift");
    b.slot(8, S::Lfo2, T::DelayModDepth, 0.2f);
    b.slot(9, S::Lfo1, T::DelayWetDry, 0.1f);
    b.groupName(1, "Tape");
    b.slot(16, S::ModWheel, T::DelayFeedback, 0.15f);
    b.slot(17, S::Velocity, T::TextureSaturationAmount, 0.3f);
    b.groupName(2, "Perform");
}

// --- Shimmer Spaces ---

void crystalBloom(Builder& b)
{
    b.osc(1, Tri, Auto, 0, 0, 0.24f, -0.3f, 0.5f);
    b.osc(2, Sine, Auto, 12, 0, 0.2f, 0.3f, 0.5f);
    b.osc(3, Saw, Auto, 7, 0, 0.07f, 0.0f, 0.3f);
    b.osc(4, Tri, Midi, 12, 0, 0.28f, 0.0f, 0.3f);
    b.env(1.0f, 0.0f, 0.6f, 0.8f, 4.0f);
    b.lfo(1, LfoShape::Sine, 0.09f, 1.0f, 0.0f, 0.4f, 0.4f, 0.3f);
    b.lfo(2, LfoShape::Sine, 0.043f, 1.0f, 0.0f, 0.3f, 0.5f, 0.4f);
    b.lfo(3, LfoShape::Triangle, 0.06f, 1.0f, 0.0f, 0.3f, 0.3f, 0.5f);
    b.drift(1, 0.06f, 0.6f, 0.5f);
    b.drift(2, 0.05f, 0.6f, 0.5f);
    b.filter(5000.0f, 0.1f);
    b.delay(0.7f, 0.4f, 0.6f, 0.2f, 0.15f);
    b.reverb(0.8f, 12.0f, 0.3f, 0.3f);
    b.shimmer(0.8f, 0.6f, 0.75f, 12.0f, 0.8f, 9000.0f);
    b.output(-6.0f);
    b.slot(0, S::Drift1, T::Osc1FineTune, 0.1f);
    b.slot(1, S::Drift2, T::Osc2FineTune, 0.12f);
    b.slot(2, S::Lfo1, T::ShimmerMix, 0.25f);
    b.slot(3, S::Lfo3, T::Osc2Pan, 0.5f);
    b.groupName(0, "Drift");
    b.slot(8, S::Lfo2, T::ShimmerTone, 0.3f);
    b.slot(9, S::Lfo1, T::ReverbMix, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::Envelope, T::ShimmerMix, 0.3f);
    b.slot(17, S::ModWheel, T::ShimmerFeedback, 0.1f);
    b.slot(18, S::Velocity, T::ShimmerMix, 0.2f);
    b.groupName(2, "Perform");
}

void frozenChoir(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.3f, -0.4f, 0.5f);
    b.osc(2, Saw, Auto, 4, -5, 0.26f, 0.4f, 0.5f);
    b.osc(3, Saw, Both, 7, 0, 0.3f, 0.0f, 0.3f);
    b.osc(4, Tri, Midi, 0, 0, 0.28f, 0.0f, 0.3f);
    b.env(1.5f, 0.0f, 0.5f, 0.85f, 6.0f);
    b.lfo(1, LfoShape::Sine, 5.0f, 1.0f, 0.0f, 0.3f, 0.5f, 0.0f);
    b.lfo(2, LfoShape::Sine, 0.12f, 1.0f, 0.0f, 0.4f, 0.4f, 0.4f);
    b.lfo(3, LfoShape::Sine, 0.05f, 1.0f, 0.0f, 0.4f, 0.4f, 0.4f);
    b.drift(1, 0.05f, 0.6f, 0.5f);
    b.filter(2200.0f, 0.3f, 0.15f);
    b.texture(0.0f, 800.0f, 0.6f, 16.0f, 1.0f, 0.0f, 0.5f);
    b.delay(0.8f, 0.6f, 0.45f, 0.25f, 0.25f);
    b.reverb(0.9f, 30.0f, 0.4f, 0.4f);
    b.shimmer(0.7f, 0.35f, 0.6f, 12.0f, 0.8f, 7000.0f);
    b.order(FxBlock::Texture, FxBlock::Filter, FxBlock::Space, FxBlock::Delay);
    b.output(-3.0f);
    b.slot(0, S::Lfo1, T::Osc1FineTune, 0.05f);
    b.slot(1, S::Lfo1, T::Osc2FineTune, 0.05f);
    b.slot(2, S::Lfo3, T::FilterCutoff, 0.3f);
    b.slot(3, S::Drift1, T::Osc2FineTune, 0.15f);
    b.groupName(0, "Vowel");
    b.slot(8, S::Lfo2, T::ShimmerMix, 0.1f);
    b.slot(9, S::Lfo2, T::DelayWetDry, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::FilterCutoff, 0.3f);
    b.slot(17, S::ModWheel, T::ShimmerMix, 0.3f);
    b.slot(18, S::Aftertouch, T::TextureResonatorFeedback, 0.15f);
    b.groupName(2, "Perform");
}

void auroraStairs(Builder& b)
{
    b.osc(1, Sine, Auto, 0, 0, 0.26f, -0.3f, 0.5f);
    b.osc(2, Tri, Auto, 7, 0, 0.2f, 0.3f, 0.5f);
    b.osc(3, Sine, Auto, 12, 0, 0.15f, 0.0f, 0.4f);
    b.osc(4, Saw, Midi, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.6f, 0.0f, 0.5f, 0.8f, 3.5f);
    b.lfo(1, LfoShape::Sine, 0.07f, 1.0f, 0.0f, 0.4f, 0.4f, 0.3f);
    b.drift(1, 0.06f, 0.5f, 0.5f);
    b.random(1, false, 0.15f);
    b.random(2, false, 0.1f);
    b.filter(4500.0f, 0.15f);
    b.delaySync(div(k1_4, 1), 0.45f, 0.6f, 0.15f, 0.2f);
    b.reverb(0.8f, 10.0f, 0.3f, 0.3f);
    b.shimmer(0.7f, 0.5f, 0.65f, 12.0f, 0.8f, 8000.0f);
    b.order(FxBlock::Filter, FxBlock::Delay, FxBlock::Texture, FxBlock::Space);
    b.output(-6.0f);
    b.slot(0, S::Random1, T::ShimmerPitchShift, 0.4f);
    b.slot(1, S::Random2, T::Osc3Pitch, 0.125f);
    b.slot(2, S::Lfo1, T::ShimmerMix, 0.2f);
    b.groupName(0, "Steps");
    b.slot(8, S::Drift1, T::Osc1FineTune, 0.1f);
    b.slot(9, S::Lfo1, T::FilterCutoff, 0.2f);
    b.groupName(1, "Drift");
    b.slot(16, S::Velocity, T::ShimmerMix, 0.2f);
    b.slot(17, S::ModWheel, T::ShimmerFeedback, 0.1f);
    b.groupName(2, "Perform");
}

void haloDrift(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.18f, -0.4f, 0.6f);
    b.osc(2, Saw, Auto, 0, 3, 0.18f, 0.4f, 0.6f);
    b.osc(3, Tri, Auto, 12, 0, 0.2f, 0.0f, 0.4f);
    b.osc(4, Saw, Midi, 0, 0, 0.22f, 0.0f, 0.3f);
    b.env(1.2f, 0.0f, 0.5f, 0.8f, 4.0f);
    b.lfo(1, LfoShape::Triangle, 0.05f, 1.0f, 0.0f, 0.5f, 0.5f, 0.8f);
    b.lfo(2, LfoShape::Sine, 0.08f, 1.0f, 0.0f, 0.4f, 0.4f, 0.5f);
    b.drift(1, 0.07f, 0.8f, 0.4f);
    b.drift(2, 0.06f, 0.8f, 0.4f);
    b.drift(3, 0.05f, 0.8f, 0.4f);
    b.drift(4, 0.08f, 0.8f, 0.4f);
    b.filter(2500.0f, 0.2f);
    b.delay(0.9f, 0.45f, 0.4f, 0.3f, 0.2f);
    b.reverb(0.85f, 16.0f, 0.5f, 0.4f);
    b.shimmer(0.7f, 0.4f, 0.6f, 7.0f, 0.8f, 6000.0f);
    b.order(FxBlock::Space, FxBlock::Filter, FxBlock::Texture, FxBlock::Delay);
    b.output(-6.0f);
    b.slot(0, S::Drift1, T::Osc1FineTune, 0.3f);
    b.slot(1, S::Drift2, T::Osc2FineTune, 0.3f);
    b.slot(2, S::Drift3, T::Osc3FineTune, 0.2f);
    b.slot(3, S::Drift4, T::Osc4FineTune, 0.2f);
    b.slot(4, S::Lfo1, T::Osc1WaveShape, 0.3f);
    b.groupName(0, "Drift");
    b.slot(8, S::Lfo2, T::ShimmerMix, 0.15f);
    b.slot(9, S::Lfo2, T::FilterCutoff, 0.25f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::ShimmerMix, 0.2f);
    b.slot(17, S::ModWheel, T::Osc4WaveShape, 0.4f);
    b.groupName(2, "Perform");
}

// --- Rhythmic Motion ---

void pulseGarden(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.22f, -0.3f, 0.4f);
    b.osc(2, Sqr, Auto, 7, 0, 0.08f, 0.3f, 0.3f, -0.3f);
    b.osc(3, Tri, Auto, 12, 0, 0.2f, 0.0f, 0.4f);
    b.osc(4, Saw, Midi, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.1f, 0.0f, 0.3f, 0.8f, 1.5f);
    b.lfoSync(1, LfoShape::Square, div(k1_8), true);
    b.lfoSync(2, LfoShape::Square, div(k1_16), true);
    b.lfo(3, LfoShape::Sine, 0.1f, 1.0f, 0.0f, 0.4f, 0.4f, 0.3f);
    b.randomSync(1, false, div(k1_8));
    b.filter(1500.0f, 0.3f);
    b.delaySync(div(k1_8, 1), 0.5f, 0.55f, 0.15f, 0.35f);
    b.reverb(0.6f, 4.0f, 0.4f, 0.25f);
    b.shimmer(0.4f, 0.1f, 0.5f, 12.0f, 0.7f, 6000.0f);
    b.order(FxBlock::Filter, FxBlock::Delay, FxBlock::Texture, FxBlock::Space);
    b.bypass(FxBlock::Texture);
    b.output(-6.0f);
    b.slot(0, S::Lfo1, T::FilterCutoff, 0.4f);
    b.slot(1, S::Lfo2, T::Osc2Level, 0.1f);
    b.slot(2, S::Random1, T::Osc1Pitch, 0.083f);
    b.slot(3, S::Lfo3, T::ShimmerMix, 0.1f);
    b.groupName(0, "Pulse");
    b.slot(8, S::Lfo1, T::Osc3Pan, 0.5f);
    b.slot(9, S::Lfo2, T::DelayWetDry, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::FilterCutoff, 0.3f);
    b.slot(17, S::ModWheel, T::DelayFeedback, 0.2f);
    b.groupName(2, "Perform");
}

void slowRatchet(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.22f, -0.3f, 0.3f);
    b.osc(2, Saw, Auto, 7, 0, 0.22f, 0.3f, 0.3f);
    b.osc(3, Sine, Both, -12, 0, 0.25f, 0.0f, 0.0f);
    b.osc(4, Tri, Midi, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.1f, 0.0f, 0.3f, 0.8f, 1.5f);
    b.lfoSync(1, LfoShape::Square, div(k1_8), true, 0.5f);
    b.lfoSync(3, LfoShape::SawDown, div(kBar), true);
    b.lfoSync(4, LfoShape::SawUp, div(k2Bars), true);
    b.lfo(2, LfoShape::Sine, 0.07f, 1.0f, 0.0f, 0.4f, 0.4f, 0.3f);
    b.filter(2000.0f, 0.25f);
    b.delaySync(div(k1_4), 0.75f, 0.5f, 0.2f, 0.4f);
    b.reverb(0.6f, 5.0f, 0.5f, 0.25f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 4000.0f);
    b.output(-6.0f);
    b.slot(0, S::Lfo1, T::Osc1Level, 0.2f);
    b.slot(1, S::Lfo1, T::Osc2Level, -0.2f);
    b.slot(2, S::Lfo3, T::Lfo1Depth, 0.5f);
    b.slot(3, S::Lfo4, T::Lfo1Rate, 0.25f);
    b.groupName(0, "Ratchet");
    b.slot(8, S::Lfo2, T::FilterCutoff, 0.3f);
    b.slot(9, S::Lfo1, T::DelayWetDry, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::FilterCutoff, 0.3f);
    b.slot(17, S::ModWheel, T::DelayFeedback, 0.15f);
    b.groupName(2, "Perform");
}

void tidalLoom(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.2f, -0.4f, 0.4f);
    b.osc(2, Tri, Auto, 7, 0, 0.2f, 0.0f, 0.4f);
    b.osc(3, Saw, Auto, 12, 0, 0.14f, 0.4f, 0.4f);
    b.osc(4, Sine, Midi, 0, 0, 0.28f, 0.0f, 0.3f);
    b.env(0.5f, 0.0f, 0.5f, 0.8f, 3.0f);
    b.lfoSync(1, LfoShape::Triangle, div(k2Bars), true, 1.0f, 0.0f);
    b.lfoSync(2, LfoShape::Triangle, div(k2Bars), true, 1.0f, 0.333f);
    b.lfoSync(3, LfoShape::Triangle, div(k2Bars), true, 1.0f, 0.667f);
    b.lfoSync(4, LfoShape::Square, div(kBar), true, 0.6f, 0.0f, 0.2f, 0.2f, 0.0f);
    b.filter(2200.0f, 0.25f);
    b.delaySync(div(k1_2, 1), 0.5f, 0.5f, 0.2f, 0.25f);
    b.reverb(0.8f, 9.0f, 0.4f, 0.35f);
    b.shimmer(0.5f, 0.2f, 0.55f, 12.0f, 0.8f, 6000.0f);
    b.order(FxBlock::Texture, FxBlock::Filter, FxBlock::Delay, FxBlock::Space);
    b.output(-6.0f);
    b.slot(0, S::Lfo1, T::Osc1Level, 0.2f);
    b.slot(1, S::Lfo2, T::Osc2Level, 0.2f);
    b.slot(2, S::Lfo3, T::Osc3Level, 0.2f);
    b.slot(3, S::Lfo4, T::FilterCutoff, 0.3f);
    b.groupName(0, "Weave");
    b.slot(8, S::Lfo4, T::ShimmerMix, 0.1f);
    b.slot(9, S::Lfo1, T::Osc1Pan, 0.4f);
    b.slot(10, S::Lfo3, T::Osc3Pan, -0.4f);
    b.groupName(1, "Space");
    b.slot(16, S::Velocity, T::FilterCutoff, 0.3f);
    b.slot(17, S::ModWheel, T::ShimmerMix, 0.3f);
    b.groupName(2, "Perform");
}

void clockworkHaze(Builder& b)
{
    b.osc(1, Saw, Auto, -12, 0, 0.24f, -0.3f, 0.3f);
    b.osc(2, Sqr, Auto, 0, 0, 0.08f, 0.3f, 0.3f, -0.3f);
    b.osc(3, Noi, Auto, 0, 0, 0.1f, 0.0f, 0.0f, -0.7f);
    b.osc(4, Saw, Midi, 0, 0, 0.22f, 0.0f, 0.2f);
    b.env(0.1f, 0.0f, 0.3f, 0.8f, 1.5f);
    b.lfoSync(1, LfoShape::Square, div(k1_8, 2), true, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    b.lfoSync(2, LfoShape::Random, div(k1_4), false, 1.0f, 0.0f, 0.3f, 0.3f, 0.0f);
    b.lfoSync(3, LfoShape::SampleHold, div(k1_16), true);
    b.lfoSync(4, LfoShape::Square, div(k1_4), true, 0.6f);
    b.filter(1200.0f, 0.35f);
    b.texture(0.3f, 330.0f, 0.5f, 10.0f, 6.0f, 0.4f);
    b.delaySync(div(k1_8), 0.6f, 0.5f, 0.2f, 0.3f);
    b.reverb(0.6f, 5.0f, 0.6f, 0.3f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 4000.0f);
    b.order(FxBlock::Texture, FxBlock::Delay, FxBlock::Filter, FxBlock::Space);
    b.output(-2.0f);
    b.slot(0, S::Lfo1, T::TextureCrushMix, 0.4f);
    b.slot(1, S::Lfo2, T::FilterCutoff, 0.3f);
    b.slot(2, S::Lfo3, T::TextureResonatorFrequency, 0.3f);
    b.slot(3, S::Lfo4, T::DelayFeedback, 0.15f);
    b.groupName(0, "Clock");
    b.slot(8, S::Lfo2, T::ReverbMix, 0.1f);
    b.groupName(1, "Haze");
    b.slot(16, S::Velocity, T::TextureCrushMix, 0.2f);
    b.slot(17, S::ModWheel, T::FilterCutoff, 0.4f);
    b.groupName(2, "Perform");
}

// --- Experimental ---

void quantumDelay(Builder& b)
{
    b.osc(1, Sine, Auto, 12, 0, 0.15f, -0.3f, 0.4f);
    b.osc(2, Tri, Auto, 0, 0, 0.15f, 0.3f, 0.4f);
    b.osc(3, Saw, Both, 0, 0, 0.1f, 0.0f, 0.2f);
    b.osc(4, Sine, Midi, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.1f, 0.0f, 0.3f, 0.8f, 1.5f);
    b.lfo(1, LfoShape::SampleHold, 4.0f, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f);
    b.randomSync(1, false, div(k1_16));
    b.random(2, true, 0.5f, 0.5f);
    b.filter(4000.0f, 0.2f);
    b.texture(0.1f, 1000.0f, 0.0f, 8.0f, 1.0f, 0.3f);
    b.delaySync(div(k1_16), 0.95f, 0.7f, 1.0f, 0.6f);
    b.reverb(0.5f, 3.0f, 0.5f, 0.2f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 5000.0f);
    b.order(FxBlock::Delay, FxBlock::Texture, FxBlock::Filter, FxBlock::Space);
    b.output(-6.0f);
    b.slot(0, S::Random1, T::DelayTime, 0.35f);
    b.slot(1, S::Random2, T::DelayFeedback, 0.15f);
    b.slot(2, S::Lfo1, T::Osc1Pitch, 0.02f);
    b.groupName(0, "Quantum");
    b.slot(8, S::Random2, T::DelayFilter, 0.2f);
    b.slot(9, S::Random1, T::TextureBitDepth, 0.2f);
    b.groupName(1, "Chaos");
    b.slot(16, S::ModWheel, T::DelayFeedback, 0.1f);
    b.slot(17, S::Velocity, T::DelayWetDry, 0.2f);
    b.groupName(2, "Perform");
}

void controlledChaos(Builder& b)
{
    b.osc(1, Saw, Auto, 0, 0, 0.18f, -0.4f, 0.6f);
    b.osc(2, Sqr, Auto, 7, 0, 0.08f, 0.4f, 0.6f, -0.3f);
    b.osc(3, Noi, Auto, 0, 0, 0.08f, 0.0f, 0.0f, -0.5f);
    b.osc(4, Saw, Both, -12, 0, 0.2f, 0.0f, 0.3f);
    b.env(0.1f, 0.0f, 0.3f, 0.8f, 1.5f);
    b.lfo(1, LfoShape::Random, 0.7f, 1.0f, 0.0f, 0.8f, 0.8f, 0.8f);
    b.lfo(2, LfoShape::SampleHold, 1.3f, 1.0f, 0.0f, 0.8f, 0.8f, 0.0f);
    b.lfo(3, LfoShape::Triangle, 0.37f, 1.0f, 0.0f, 0.8f, 0.8f, 0.8f);
    b.drift(1, 2.0f, 1.0f, 0.2f);
    b.drift(2, 1.0f, 1.0f, 0.2f);
    b.random(1, true, 4.0f, 0.2f);
    b.random(2, false, 2.0f);
    b.filter(1500.0f, 0.6f, 0.0f, 0.4f);
    b.texture(0.6f, 330.0f, 0.8f, 6.0f, 4.0f, 0.3f);
    b.delay(0.37f, 0.7f, 0.5f, 0.6f, 0.3f);
    b.reverb(0.7f, 6.0f, 0.5f, 0.3f);
    b.shimmer(0.5f, 0.1f, 0.5f, 12.0f, 0.7f, 5000.0f);
    b.output(-3.0f);
    b.slot(0, S::Drift1, T::Osc1Pitch, 0.1f);
    b.slot(1, S::Lfo1, T::FilterCutoff, 0.4f);
    b.slot(2, S::Lfo2, T::TextureResonatorFrequency, 0.3f);
    b.slot(3, S::Random1, T::Osc2Pitch, 0.08f);
    b.slot(4, S::Lfo3, T::TextureSaturationAmount, 0.25f);
    b.groupName(0, "Chaos");
    b.slot(8, S::Random2, T::TextureCrushMix, 0.2f);
    b.slot(9, S::Drift2, T::FilterResonance, 0.2f);
    b.slot(10, S::Lfo1, T::DelayTime, 0.1f);
    b.groupName(1, "Order");
    b.slot(16, S::ModWheel, T::FilterCutoff, 0.4f);
    b.slot(17, S::Velocity, T::TextureCrushMix, 0.3f);
    b.groupName(2, "Perform");
    // D "Spare": zusätzliche, abgeschaltete Routings (Gruppenschalter aus, zum Einschalten gedacht)
    b.slot(24, S::Random1, T::Osc4Pitch, 0.3f);
    b.slot(25, S::Lfo2, T::OutputPan, 0.5f);
    b.groupName(3, "Spare");
    b.groupOff(3);
}

void brokenRadio(Builder& b)
{
    b.osc(1, Noi, Auto, 0, 0, 0.4f, -0.3f, 0.0f, 0.0f);
    b.osc(2, Sqr, Auto, 12, 0, 0.12f, 0.3f, 0.3f, -0.3f);
    b.osc(3, Saw, Auto, -12, 33, 0.25f, 0.0f, 0.3f);
    b.osc(4, Sine, Midi, 0, 0, 0.25f, 0.0f, 0.2f);
    b.env(0.1f, 0.0f, 0.3f, 0.8f, 1.5f);
    b.lfo(1, LfoShape::Random, 0.3f, 1.0f, 0.0f, 0.6f, 0.6f, 0.0f);
    b.lfo(2, LfoShape::SampleHold, 2.0f, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f);
    b.randomSync(1, false, div(k1_8));
    b.random(2, true, 0.9f, 0.3f);
    b.filter(1500.0f, 0.5f, 0.5f);
    b.texture(0.5f, 1800.0f, 0.6f, 5.0f, 12.0f, 0.5f);
    b.delay(0.13f, 0.5f, 0.5f, 0.4f, 0.15f);
    b.reverb(0.2f, 0.8f, 0.5f, 0.3f);
    b.shimmer(0.4f, 0.0f, 0.5f, 12.0f, 0.7f, 5000.0f);
    b.order(FxBlock::Texture, FxBlock::Filter, FxBlock::Space, FxBlock::Delay);
    b.output(0.0f);
    b.slot(0, S::Random1, T::FilterCutoff, 0.5f);
    b.slot(1, S::Lfo1, T::FilterCutoff, 0.3f);
    b.slot(2, S::Lfo2, T::Osc3Pitch, 0.04f);
    b.slot(3, S::Random2, T::TextureCrushRate, 0.3f);
    b.groupName(0, "Tuning");
    b.slot(8, S::Random2, T::TextureResonatorFrequency, 0.3f);
    b.groupName(1, "Static");
    b.slot(16, S::ModWheel, T::TextureCrushMix, 0.4f);
    b.slot(17, S::Velocity, T::FilterCutoff, 0.3f);
    b.groupName(2, "Perform");
}

void seedOfNoise(Builder& b)
{
    b.osc(1, Noi, Auto, 0, 0, 0.4f, -0.4f, 0.0f, -0.4f);
    b.osc(2, Noi, Auto, 0, 0, 0.3f, 0.4f, 0.0f, -0.8f);
    b.osc(3, Sine, Auto, 19, 0, 0.08f, 0.0f, 0.5f);
    b.osc(4, Saw, Midi, 0, 0, 0.22f, 0.0f, 0.3f);
    b.env(0.5f, 0.0f, 0.5f, 0.8f, 3.0f);
    b.lfo(1, LfoShape::Triangle, 0.15f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f);
    b.lfo(2, LfoShape::Sine, 0.4f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f);
    b.drift(1, 0.1f, 1.0f, 0.3f);
    b.drift(2, 0.2f, 1.0f, 0.3f);
    b.random(1, true, 0.3f, 1.0f);
    b.random(2, false, 0.2f);
    b.filter(800.0f, 0.55f, 0.5f);
    b.texture(0.2f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f);
    b.delay(0.6f, 0.6f, 0.4f, 0.4f, 0.25f);
    b.reverb(0.8f, 10.0f, 0.5f, 0.5f);
    b.shimmer(0.5f, 0.2f, 0.5f, 12.0f, 0.7f, 5000.0f);
    b.bypass(FxBlock::Delay);
    b.output(-2.0f);
    b.slot(0, S::Drift1, T::Osc1WaveShape, 0.5f);
    b.slot(1, S::Drift2, T::Osc2WaveShape, 0.5f);
    b.slot(2, S::Lfo1, T::FilterCutoff, 0.3f);
    b.slot(3, S::Random1, T::FilterCutoff, 0.15f);
    b.groupName(0, "Seed");
    b.slot(8, S::Random2, T::ReverbSize, 0.2f);
    b.slot(9, S::Lfo2, T::ShimmerMix, 0.1f);
    b.groupName(1, "Space");
    b.slot(16, S::ModWheel, T::FilterResonance, 0.2f);
    b.slot(17, S::Velocity, T::FilterCutoff, 0.3f);
    b.groupName(2, "Perform");
}

struct Entry
{
    const char* name;
    Category category;
    juce::StringArray tags;
    const char* description;
    std::uint32_t seed;
    Define define;
};

const std::vector<Entry>& entries()
{
    static const std::vector<Entry> list = {
        {"Frozen Horizon", Category::Atmospheres, {"Ambient", "Slow", "Shimmer"},
         "A wide, slowly beating pad with a 35 s reverb decay: hold the tail by switching Freeze on while you play.",
         0xA7101u, frozenHorizon},
        {"Endless Fog", Category::Atmospheres, {"Ambient", "Dark", "Generative"},
         "A dark bed of noise and sines that keeps changing colour as random walks move filter and reverb.",
         0xA7102u, endlessFog},
        {"Arctic Sleep", Category::Atmospheres, {"Ambient", "Bright", "Slow", "Shimmer"},
         "High, pure sines under a cold shimmer that breathes in and out over about half a minute.",
         0xA7103u, arcticSleep},
        {"Glass Meadow", Category::Atmospheres, {"Ambient", "Bright", "Generative"},
         "Triangle and sine chords that ring through a tuned resonator, as if wind passes over glass.",
         0xA7104u, glassMeadow},

        {"Deep Reactor", Category::Drones, {"Drone", "Dark", "Slow"},
         "A sub-heavy, slowly beating drone with a saturated core and a filter that never quite sits still.",
         0xD2101u, deepReactor},
        {"Black Resonance", Category::Drones, {"Drone", "Dark", "Experimental"},
         "Noise feeds a tuned comb resonator at 110 Hz and turns into a dark, singing hum.",
         0xD2102u, blackResonance},
        {"Iron Lung", Category::Drones, {"Drone", "Dark", "Slow"},
         "A mechanical breathing drone: two out-of-phase LFOs swell saw and square layers through a driven filter.",
         0xD2103u, ironLung},
        {"Tectonic Hymn", Category::Drones, {"Drone", "Ambient", "Slow"},
         "Stacked fifths and octaves drift apart a few cents each, a huge hymn that moves like plates of rock.",
         0xD2104u, tectonicHymn},

        {"Echo Clouds", Category::DubAtmospheres, {"Dub", "Ambient", "Slow"},
         "Soft pads dissolve into dotted-quarter tape echoes that smear into a warm, rolling cloud.",
         0xB3101u, echoClouds},
        {"Dub Nebula", Category::DubAtmospheres, {"Dub", "Dark", "Generative"},
         "A dark noise-and-saw pad pushed into a long, wobbling tape feedback that slowly blooms.",
         0xB3102u, dubNebula},
        {"Feedback Rain", Category::DubAtmospheres, {"Dub", "Generative", "Bright"},
         "Random level and pitch steps fall into a bright eighth-note delay with high feedback, like rain on tape.",
         0xB3103u, feedbackRain},
        {"Tape Lagoon", Category::DubAtmospheres, {"Dub", "Ambient", "Dark"},
         "Warm saturated sines sit in a deep, wobbling tape echo, a calm lagoon with a worn edge.",
         0xB3104u, tapeLagoon},

        {"Crystal Bloom", Category::ShimmerSpaces, {"Shimmer", "Bright", "Ambient"},
         "Bright triangle and sine tones open into a big octave shimmer that swells and recedes.",
         0xC4101u, crystalBloom},
        {"Frozen Choir", Category::ShimmerSpaces, {"Shimmer", "Ambient", "Slow"},
         "A vowel-like choir of detuned saws with vibrato and shimmer; switch Freeze on to hold the reverb tail.",
         0xC4102u, frozenChoir},
        {"Aurora Stairs", Category::ShimmerSpaces, {"Shimmer", "Bright", "Generative"},
         "The shimmer pitch hops randomly up and down like stairs while soft sines wander in the space.",
         0xC4103u, auroraStairs},
        {"Halo Drift", Category::ShimmerSpaces, {"Shimmer", "Slow", "Experimental"},
         "Four drifting saws and triangles circle in a halo of fifths-shimmer, never repeating.",
         0xC4104u, haloDrift},

        {"Pulse Garden", Category::RhythmicMotion, {"Rhythmic", "Bright", "Ambient"},
         "Host-locked square LFOs pulse the filter in eighths while random pitch steps and a dotted delay grow a garden of notes.",
         0xE5101u, pulseGarden},
        {"Slow Ratchet", Category::RhythmicMotion, {"Rhythmic", "Dub", "Slow"},
         "A square LFO gates two saws against each other and its speed and depth ramp across the bar, ratcheting into a quarter-note delay.",
         0xE5102u, slowRatchet},
        {"Tidal Loom", Category::RhythmicMotion, {"Rhythmic", "Ambient", "Slow"},
         "Three triangle LFOs two bars long, shifted by thirds, weave the layers in and out like a tide.",
         0xE5103u, tidalLoom},
        {"Clockwork Haze", Category::RhythmicMotion, {"Rhythmic", "Dark", "Generative"},
         "Tempo-synced square and sample-and-hold LFOs tick through a bit crusher and a resonator inside a dark haze.",
         0xE5104u, clockworkHaze},

        {"Quantum Delay", Category::Experimental, {"Experimental", "Dub", "Generative"},
         "A near-runaway sixteenth delay whose time is shuffled at random, so echoes jump and glide in pitch.",
         0xF6101u, quantumDelay},
        {"Controlled Chaos", Category::Experimental, {"Experimental", "Dark", "Generative"},
         "Fast drifts and random LFOs push a driven filter, resonator and crusher around inside a fixed frame.",
         0xF6102u, controlledChaos},
        {"Broken Radio", Category::Experimental, {"Experimental", "Dark", "Rhythmic"},
         "A bandpass-filtered noise radio that tunes itself randomly, crushed down to five bits.",
         0xF6103u, brokenRadio},
        {"Seed Of Noise", Category::Experimental, {"Experimental", "Generative", "Ambient"},
         "Two noise layers change colour with every seed while all LFO randomness knobs sit at full.",
         0xF6104u, seedOfNoise},
    };
    return list;
}

// Auf sechs gültige Stellen runden: macht den Text lesbar und unabhängig von Rundungsresten der
// Parameter-Skalierung (Plattformunterschiede der Fließkomma-Funktionen).
double roundSix(double v)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return std::strtod(buf, nullptr);
}

void roundParameters(Preset& p)
{
    auto* object = p.parameters.getDynamicObject();
    if (object == nullptr)
        return;
    for (const auto& property : object->getProperties())
    {
        if (property.value.isBool())
            continue;
        object->setProperty(property.name, roundSix(static_cast<double>(property.value)));
    }
    // Slot 1..8: derselbe (gerundete) Wert wie der Parameter, damit der Zustand in sich stimmig bleibt.
    for (int i = 0; i < kNumAutomatableSlots; ++i)
        p.state.slots[static_cast<std::size_t>(i)].amount =
            static_cast<float>(static_cast<double>(object->getProperty(juce::Identifier(slotAmountId(i)))));
}

// ---------------------------------------------------------------------------------------------
// Render

class FixedPlayHead : public juce::AudioPlayHead
{
public:
    void setSample(long long sample)
    {
        juce::AudioPlayHead::PositionInfo info;
        const double seconds = static_cast<double>(sample) / kRenderSampleRate;
        info.setIsPlaying(true);
        info.setBpm(kRenderBpm);
        info.setTimeInSamples(sample);
        info.setTimeInSeconds(seconds);
        info.setPpqPosition(seconds * kRenderBpm / 60.0);
        position_ = info;
    }
    juce::Optional<PositionInfo> getPosition() const override { return position_; }

private:
    juce::Optional<PositionInfo> position_;
};

} // namespace

Bank buildFactoryBank()
{
    Bank bank;
    bank.readOnly = true;
    for (const auto& e : entries())
    {
        DubgedriftedProcessor processor; // frische Standardwerte für jedes Preset
        Builder builder(processor.parameters(), e.seed);
        e.define(builder);
        auto preset = capturePreset(processor.parameters(), builder.state(), e.name, e.category, e.tags,
                                    "Dubgedrifted", e.description);
        roundParameters(preset);
        bank.presets.push_back(std::move(preset));
    }
    return bank;
}

Render renderPreset(const Preset& preset, double seconds, bool withNote)
{
    DubgedriftedProcessor processor;
    applyPresetValues(processor.parameters(), preset);
    processor.setPluginState(preset.state);
    processor.setRateAndBufferSizeDetails(kRenderSampleRate, kRenderBlock);
    processor.prepareToPlay(kRenderSampleRate, kRenderBlock);
    FixedPlayHead playHead;
    processor.setPlayHead(&playHead);

    const int blocks = static_cast<int>(std::lround(seconds * kRenderSampleRate / kRenderBlock));
    Render out;
    out.left.reserve(static_cast<std::size_t>(blocks) * kRenderBlock);
    out.right.reserve(static_cast<std::size_t>(blocks) * kRenderBlock);
    juce::AudioBuffer<float> buffer(2, kRenderBlock);
    for (int b = 0; b < blocks; ++b)
    {
        playHead.setSample(static_cast<long long>(b) * kRenderBlock);
        juce::MidiBuffer midi;
        if (withNote && b == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
        if (withNote && b == blocks * 2 / 3)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        buffer.clear();
        processor.processBlock(buffer, midi);
        out.left.insert(out.left.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kRenderBlock);
        out.right.insert(out.right.end(), buffer.getReadPointer(1), buffer.getReadPointer(1) + kRenderBlock);
    }
    processor.releaseResources();
    return out;
}

Stats analyse(const Render& r)
{
    Stats s;
    const std::size_t n = std::min(r.left.size(), r.right.size());
    if (n == 0)
        return s;
    constexpr double kMinus1Db = 0.8912509381337456; // 10^(-1/20)
    double sum = 0.0, peak = 0.0;
    std::size_t near = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double l = r.left[i], rr = r.right[i];
        if (!std::isfinite(l) || !std::isfinite(rr))
        {
            s.finite = false;
            continue;
        }
        sum += l * l + rr * rr;
        const double m = std::max(std::abs(l), std::abs(rr));
        peak = std::max(peak, m);
        if (m > kMinus1Db)
            ++near;
    }
    const double rms = std::sqrt(sum / static_cast<double>(2 * n));
    s.rmsDb = rms > 0.0 ? 20.0 * std::log10(rms) : -200.0;
    s.peakDb = peak > 0.0 ? 20.0 * std::log10(peak) : -200.0;
    s.fractionAboveMinus1 = static_cast<double>(near) / static_cast<double>(n);
    return s;
}

} // namespace dd::factory
