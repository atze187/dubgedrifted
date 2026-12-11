#include "plugin/ParameterLayout.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include "engine/Drift.h"
#include "engine/Lfo.h"
#include "engine/RandomSource.h"
#include "engine/Sync.h"
#include "engine/fx/TapeDelay.h"

namespace dd {

namespace {

enum class Kind { Float, Bool, Choice };

using Apply = std::function<void(EngineParams&, float)>;

// Beschreibung eines Parameters: Layout und Abbildung auf EngineParams aus einer Quelle.
struct Spec
{
    juce::String id;
    juce::String name;
    Kind kind = Kind::Float;
    float min = 0.0f, max = 1.0f, def = 0.0f;
    float centre = 0.0f;   // Skew-Mitte (0 = linear)
    float interval = 0.0f; // Schrittweite (0 = stufenlos)
    juce::String unit;
    juce::StringArray choices;
    Apply apply;
};

int toIndex(float v, int count) { return std::clamp(static_cast<int>(std::lround(v)), 0, count - 1); }
bool toBool(float v) { return v >= 0.5f; }

juce::StringArray divisionNames()
{
    juce::StringArray a;
    for (int i = 0; i < syncDivisionCount(); ++i)
        a.add(juce::String::fromUTF8(syncDivisionName(i)));
    return a;
}

Spec floatSpec(juce::String id, juce::String name, float min, float max, float def, juce::String unit, Apply apply,
               float centre = 0.0f, float interval = 0.0f)
{
    Spec s;
    s.id = std::move(id);
    s.name = std::move(name);
    s.kind = Kind::Float;
    s.min = min;
    s.max = max;
    s.def = def;
    s.centre = centre;
    s.interval = interval;
    s.unit = std::move(unit);
    s.apply = std::move(apply);
    return s;
}

Spec boolSpec(juce::String id, juce::String name, bool def, Apply apply)
{
    Spec s;
    s.id = std::move(id);
    s.name = std::move(name);
    s.kind = Kind::Bool;
    s.def = def ? 1.0f : 0.0f;
    s.apply = std::move(apply);
    return s;
}

Spec choiceSpec(juce::String id, juce::String name, juce::StringArray choices, int def, Apply apply)
{
    Spec s;
    s.id = std::move(id);
    s.name = std::move(name);
    s.kind = Kind::Choice;
    s.choices = std::move(choices);
    s.def = static_cast<float>(def);
    s.apply = std::move(apply);
    return s;
}

std::vector<Spec> buildSpecs()
{
    std::vector<Spec> v;
    const EngineParams d{};
    const juce::StringArray divisions = divisionNames();

    for (int i = 0; i < 4; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        const juce::String id = "dd.osc" + juce::String(i + 1) + ".";
        const juce::String nm = "Osc " + juce::String(i + 1) + " ";
        const OscParams& o = d.osc[si];
        v.push_back(choiceSpec(id + "wave", nm + "Wave", {"Sine", "Triangle", "Saw", "Square", "Noise"},
                               static_cast<int>(o.wave),
                               [si](EngineParams& p, float x) { p.osc[si].wave = static_cast<Waveform>(toIndex(x, 5)); }));
        v.push_back(floatSpec(id + "shape", nm + "Shape", -1.0f, 1.0f, o.shape, "",
                              [si](EngineParams& p, float x) { p.osc[si].shape = x; }));
        v.push_back(choiceSpec(id + "mode", nm + "Mode", {"Auto", "MIDI", "Both"}, static_cast<int>(o.mode),
                               [si](EngineParams& p, float x) { p.osc[si].mode = static_cast<OscMode>(toIndex(x, 3)); }));
        v.push_back(floatSpec(id + "semitones", nm + "Semitones", -48.0f, 48.0f, o.semitones, "st",
                              [si](EngineParams& p, float x) { p.osc[si].semitones = x; }, 0.0f, 1.0f));
        v.push_back(floatSpec(id + "cents", nm + "Cents", -100.0f, 100.0f, o.cents, "ct",
                              [si](EngineParams& p, float x) { p.osc[si].cents = x; }));
        v.push_back(floatSpec(id + "level", nm + "Level", 0.0f, 1.0f, o.level, "",
                              [si](EngineParams& p, float x) { p.osc[si].level = x; }));
        v.push_back(floatSpec(id + "pan", nm + "Pan", -1.0f, 1.0f, o.pan, "",
                              [si](EngineParams& p, float x) { p.osc[si].pan = x; }));
        v.push_back(boolSpec(id + "mute", nm + "Mute", o.mute,
                             [si](EngineParams& p, float x) { p.osc[si].mute = toBool(x); }));
        v.push_back(floatSpec(id + "width", nm + "Stereo Width", 0.0f, 1.0f, o.phaseOffset, "",
                              [si](EngineParams& p, float x) { p.osc[si].phaseOffset = x; }));
    }

    v.push_back(floatSpec("dd.global.root", "Root", 0.0f, 127.0f, d.root, "",
                          [](EngineParams& p, float x) { p.root = x; }, 0.0f, 1.0f));

    v.push_back(floatSpec("dd.env.attack", "Env Attack", 0.0f, 20.0f, d.env.attack, "s",
                          [](EngineParams& p, float x) { p.env.attack = x; }, 1.0f));
    v.push_back(floatSpec("dd.env.hold", "Env Hold", 0.0f, 20.0f, d.env.hold, "s",
                          [](EngineParams& p, float x) { p.env.hold = x; }, 1.0f));
    v.push_back(floatSpec("dd.env.decay", "Env Decay", 0.0f, 20.0f, d.env.decay, "s",
                          [](EngineParams& p, float x) { p.env.decay = x; }, 1.0f));
    v.push_back(floatSpec("dd.env.sustain", "Env Sustain", 0.0f, 1.0f, d.env.sustain, "",
                          [](EngineParams& p, float x) { p.env.sustain = x; }));
    v.push_back(floatSpec("dd.env.release", "Env Release", 0.0f, 30.0f, d.env.release, "s",
                          [](EngineParams& p, float x) { p.env.release = x; }, 1.5f));

    for (int i = 0; i < 4; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        const juce::String id = "dd.lfo" + juce::String(i + 1) + ".";
        const juce::String nm = "LFO " + juce::String(i + 1) + " ";
        const LfoParams& l = d.lfo[si];
        v.push_back(choiceSpec(id + "shape", nm + "Shape",
                               {"Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Random", "Sample & Hold"},
                               static_cast<int>(l.shape),
                               [si](EngineParams& p, float x) { p.lfo[si].shape = static_cast<LfoShape>(toIndex(x, 7)); }));
        v.push_back(floatSpec(id + "rate", nm + "Rate", Lfo::kMinRateHz, Lfo::kMaxRateHz, l.rateHz, "Hz",
                              [si](EngineParams& p, float x) { p.lfo[si].rateHz = x; }, 1.0f));
        v.push_back(boolSpec(id + "sync", nm + "Sync", l.tempoSync,
                             [si](EngineParams& p, float x) { p.lfo[si].tempoSync = toBool(x); }));
        v.push_back(choiceSpec(id + "division", nm + "Division", divisions, l.division.index,
                               [si](EngineParams& p, float x) { p.lfo[si].division.index = toIndex(x, syncDivisionCount()); }));
        v.push_back(floatSpec(id + "depth", nm + "Depth", 0.0f, 1.0f, l.depth, "",
                              [si](EngineParams& p, float x) { p.lfo[si].depth = x; }));
        v.push_back(floatSpec(id + "phase", nm + "Phase", 0.0f, 1.0f, l.phase, "",
                              [si](EngineParams& p, float x) { p.lfo[si].phase = x; }));
        v.push_back(boolSpec(id + "retrigger", nm + "Retrigger", l.retrigger,
                             [si](EngineParams& p, float x) { p.lfo[si].retrigger = toBool(x); }));
        v.push_back(boolSpec(id + "hostLock", nm + "Host Lock", l.hostLock,
                             [si](EngineParams& p, float x) { p.lfo[si].hostLock = toBool(x); }));
        v.push_back(floatSpec(id + "rateDrift", nm + "Rate Drift", 0.0f, 1.0f, l.rateDrift, "",
                              [si](EngineParams& p, float x) { p.lfo[si].rateDrift = x; }));
        v.push_back(floatSpec(id + "depthDrift", nm + "Depth Drift", 0.0f, 1.0f, l.depthDrift, "",
                              [si](EngineParams& p, float x) { p.lfo[si].depthDrift = x; }));
        v.push_back(floatSpec(id + "shapeDrift", nm + "Shape Drift", 0.0f, 1.0f, l.shapeDrift, "",
                              [si](EngineParams& p, float x) { p.lfo[si].shapeDrift = x; }));
    }

    for (int i = 0; i < 4; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        const juce::String id = "dd.drift" + juce::String(i + 1) + ".";
        const juce::String nm = "Drift " + juce::String(i + 1) + " ";
        const DriftParams& dr = d.drift[si];
        v.push_back(floatSpec(id + "rate", nm + "Rate", Drift::kMinRateHz, Drift::kMaxRateHz, dr.rateHz, "Hz",
                              [si](EngineParams& p, float x) { p.drift[si].rateHz = x; }, 0.1f));
        v.push_back(floatSpec(id + "range", nm + "Range", 0.0f, 1.0f, dr.range, "",
                              [si](EngineParams& p, float x) { p.drift[si].range = x; }));
        v.push_back(floatSpec(id + "smoothing", nm + "Smoothing", 0.0f, 1.0f, dr.smoothing, "",
                              [si](EngineParams& p, float x) { p.drift[si].smoothing = x; }));
    }

    for (int i = 0; i < 2; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        const juce::String id = "dd.random" + juce::String(i + 1) + ".";
        const juce::String nm = "Random " + juce::String(i + 1) + " ";
        const RandomParams& r = d.random[si];
        v.push_back(choiceSpec(id + "mode", nm + "Mode", {"Sample & Hold", "Slew"}, r.slew ? 1 : 0,
                               [si](EngineParams& p, float x) { p.random[si].slew = toIndex(x, 2) == 1; }));
        v.push_back(floatSpec(id + "rate", nm + "Rate", RandomSource::kMinRateHz, RandomSource::kMaxRateHz, r.rateHz, "Hz",
                              [si](EngineParams& p, float x) { p.random[si].rateHz = x; }, 2.0f));
        v.push_back(boolSpec(id + "sync", nm + "Sync", r.tempoSync,
                             [si](EngineParams& p, float x) { p.random[si].tempoSync = toBool(x); }));
        v.push_back(choiceSpec(id + "division", nm + "Division", divisions, r.division.index,
                               [si](EngineParams& p, float x) { p.random[si].division.index = toIndex(x, syncDivisionCount()); }));
        v.push_back(floatSpec(id + "slewTime", nm + "Slew Time", RandomSource::kMinSlewTime, RandomSource::kMaxSlewTime,
                              r.slewTime, "s", [si](EngineParams& p, float x) { p.random[si].slewTime = x; }, 0.3f));
        v.push_back(boolSpec(id + "noteTrigger", nm + "Note Trigger", r.noteTrigger,
                             [si](EngineParams& p, float x) { p.random[si].noteTrigger = toBool(x); }));
    }

    v.push_back(floatSpec("dd.filter.cutoff", "Filter Cutoff", 20.0f, 20000.0f, d.filter.cutoffHz, "Hz",
                          [](EngineParams& p, float x) { p.filter.cutoffHz = x; }, 1000.0f));
    v.push_back(floatSpec("dd.filter.resonance", "Filter Resonance", 0.0f, 1.0f, d.filter.resonance, "",
                          [](EngineParams& p, float x) { p.filter.resonance = x; }));
    v.push_back(floatSpec("dd.filter.type", "Filter Type", 0.0f, 1.0f, d.filter.type, "",
                          [](EngineParams& p, float x) { p.filter.type = x; }));
    v.push_back(floatSpec("dd.filter.drive", "Filter Drive", 0.0f, 1.0f, d.filter.drive, "",
                          [](EngineParams& p, float x) { p.filter.drive = x; }));
    v.push_back(floatSpec("dd.filter.mix", "Filter Mix", 0.0f, 1.0f, d.filter.mix, "",
                          [](EngineParams& p, float x) { p.filter.mix = x; }));

    v.push_back(floatSpec("dd.texture.saturation", "Texture Saturation", 0.0f, 1.0f, d.texture.saturation, "",
                          [](EngineParams& p, float x) { p.texture.saturation = x; }));
    v.push_back(floatSpec("dd.texture.resonatorFreq", "Texture Resonator Freq", 20.0f, 20000.0f,
                          d.texture.resonatorFreqHz, "Hz", [](EngineParams& p, float x) { p.texture.resonatorFreqHz = x; },
                          1000.0f));
    v.push_back(floatSpec("dd.texture.resonatorFeedback", "Texture Resonator Feedback", 0.0f, 0.98f,
                          d.texture.resonatorFeedback, "", [](EngineParams& p, float x) { p.texture.resonatorFeedback = x; }));
    v.push_back(floatSpec("dd.texture.bitDepth", "Texture Bit Depth", 1.0f, 16.0f, d.texture.bitDepth, "bit",
                          [](EngineParams& p, float x) { p.texture.bitDepth = x; }));
    v.push_back(floatSpec("dd.texture.crushRate", "Texture Crush Rate", 1.0f, 64.0f, d.texture.crushRate, "",
                          [](EngineParams& p, float x) { p.texture.crushRate = x; }, 8.0f));
    v.push_back(floatSpec("dd.texture.crushMix", "Texture Crush Mix", 0.0f, 1.0f, d.texture.crushMix, "",
                          [](EngineParams& p, float x) { p.texture.crushMix = x; }));
    v.push_back(floatSpec("dd.texture.mix", "Texture Mix", 0.0f, 1.0f, d.texture.mix, "",
                          [](EngineParams& p, float x) { p.texture.mix = x; }));

    v.push_back(floatSpec("dd.delay.time", "Delay Time", 0.001f, TapeDelay::kMaxTimeSeconds, d.delay.timeSeconds, "s",
                          [](EngineParams& p, float x) { p.delay.timeSeconds = x; }, 0.5f));
    v.push_back(boolSpec("dd.delay.sync", "Delay Sync", d.delay.sync,
                         [](EngineParams& p, float x) { p.delay.sync = toBool(x); }));
    v.push_back(choiceSpec("dd.delay.division", "Delay Division", divisions, d.delay.division.index,
                           [](EngineParams& p, float x) { p.delay.division.index = toIndex(x, syncDivisionCount()); }));
    v.push_back(floatSpec("dd.delay.feedback", "Delay Feedback", 0.0f, 1.1f, d.delay.feedback, "",
                          [](EngineParams& p, float x) { p.delay.feedback = x; }));
    v.push_back(floatSpec("dd.delay.tone", "Delay Tone", 0.0f, 1.0f, d.delay.tone, "",
                          [](EngineParams& p, float x) { p.delay.tone = x; }));
    v.push_back(floatSpec("dd.delay.wow", "Delay Wow", 0.0f, 1.0f, d.delay.wow, "",
                          [](EngineParams& p, float x) { p.delay.wow = x; }));
    v.push_back(floatSpec("dd.delay.mix", "Delay Mix", 0.0f, 1.0f, d.delay.wetDry, "",
                          [](EngineParams& p, float x) { p.delay.wetDry = x; }));

    v.push_back(floatSpec("dd.reverb.size", "Reverb Size", 0.0f, 1.0f, d.reverb.size, "",
                          [](EngineParams& p, float x) { p.reverb.size = x; }));
    v.push_back(floatSpec("dd.reverb.decay", "Reverb Decay", 0.1f, 60.0f, d.reverb.decay, "s",
                          [](EngineParams& p, float x) { p.reverb.decay = x; }, 3.0f));
    v.push_back(floatSpec("dd.reverb.damping", "Reverb Damping", 0.0f, 1.0f, d.reverb.damping, "",
                          [](EngineParams& p, float x) { p.reverb.damping = x; }));
    v.push_back(floatSpec("dd.reverb.mix", "Reverb Mix", 0.0f, 1.0f, d.reverb.mix, "",
                          [](EngineParams& p, float x) { p.reverb.mix = x; }));
    v.push_back(boolSpec("dd.reverb.freeze", "Reverb Freeze", d.freeze,
                         [](EngineParams& p, float x) { p.freeze = toBool(x); }));

    v.push_back(floatSpec("dd.shimmer.amount", "Shimmer Amount", 0.0f, 1.0f, d.shimmer.amount, "",
                          [](EngineParams& p, float x) { p.shimmer.amount = x; }));
    v.push_back(floatSpec("dd.shimmer.mix", "Shimmer Mix", 0.0f, 1.0f, d.shimmer.mix, "",
                          [](EngineParams& p, float x) { p.shimmer.mix = x; }));
    v.push_back(floatSpec("dd.shimmer.feedback", "Shimmer Feedback", 0.0f, 0.95f, d.shimmer.feedback, "",
                          [](EngineParams& p, float x) { p.shimmer.feedback = x; }));
    v.push_back(floatSpec("dd.shimmer.pitch", "Shimmer Pitch", -24.0f, 24.0f, d.shimmer.semitones, "st",
                          [](EngineParams& p, float x) { p.shimmer.semitones = x; }));
    v.push_back(floatSpec("dd.shimmer.diffusion", "Shimmer Diffusion", 0.0f, 1.0f, d.shimmer.diffusion, "",
                          [](EngineParams& p, float x) { p.shimmer.diffusion = x; }));
    v.push_back(floatSpec("dd.shimmer.tone", "Shimmer Tone", 200.0f, 18000.0f, d.shimmer.toneHz, "Hz",
                          [](EngineParams& p, float x) { p.shimmer.toneHz = x; }, 3000.0f));

    v.push_back(floatSpec("dd.output.pan", "Output Pan", -1.0f, 1.0f, d.output.pan, "",
                          [](EngineParams& p, float x) { p.output.pan = x; }));
    v.push_back(floatSpec("dd.output.width", "Output Width", 0.0f, 2.0f, d.output.width, "",
                          [](EngineParams& p, float x) { p.output.width = x; }));
    v.push_back(floatSpec("dd.output.volume", "Output Volume", -60.0f, 12.0f, d.output.volumeDb, "dB",
                          [](EngineParams& p, float x) { p.output.volumeDb = x; }));

    for (int i = 0; i < kNumAutomatableSlots; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        v.push_back(floatSpec(slotAmountId(i), "Mod Slot " + juce::String(i + 1) + " Amount", -1.0f, 1.0f, 0.0f, "",
                              [si](EngineParams& p, float x) { p.slots[si].amount = x; }));
    }
    return v;
}

const std::vector<Spec>& specs()
{
    static const std::vector<Spec> s = buildSpecs();
    return s;
}

juce::NormalisableRange<float> rangeOf(const Spec& s)
{
    juce::NormalisableRange<float> r(s.min, s.max, s.interval);
    if (s.centre > s.min && s.centre < s.max)
        r.setSkewForCentre(s.centre);
    return r;
}


std::unique_ptr<juce::RangedAudioParameter> makeParameter(const Spec& s)
{
    const juce::ParameterID pid{s.id, kParameterVersion};
    switch (s.kind)
    {
    case Kind::Bool:
        return std::make_unique<juce::AudioParameterBool>(pid, s.name, s.def >= 0.5f);
    case Kind::Choice:
        return std::make_unique<juce::AudioParameterChoice>(pid, s.name, s.choices, static_cast<int>(s.def));
    case Kind::Float:
        break;
    }
    return std::make_unique<juce::AudioParameterFloat>(pid, s.name, rangeOf(s), s.def,
                                                       juce::AudioParameterFloatAttributes().withLabel(s.unit));
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& s : specs())
        layout.add(makeParameter(s));
    return layout;
}

const std::vector<juce::String>& parameterIds()
{
    static const std::vector<juce::String> ids = [] {
        std::vector<juce::String> v;
        for (const auto& s : specs())
            v.push_back(s.id);
        return v;
    }();
    return ids;
}

juce::String slotAmountId(int slot)
{
    return "dd.mod.slot" + juce::String(std::clamp(slot, 0, kNumAutomatableSlots - 1) + 1) + ".amount";
}

ParamCache::ParamCache(const juce::AudioProcessorValueTreeState& apvts)
{
    for (const auto& s : specs())
    {
        const std::atomic<float>* value = apvts.getRawParameterValue(s.id);
        jassert(value != nullptr);
        if (value != nullptr)
            entries_.push_back({value, &s.apply});
    }
}

void ParamCache::read(EngineParams& p) const
{
    for (const auto& e : entries_)
        (*e.apply)(p, e.value->load(std::memory_order_relaxed));
}

EngineParams buildEngineParams(const juce::AudioProcessorValueTreeState& apvts, const PluginState& state)
{
    EngineParams p;
    applyPluginState(state, p);
    ParamCache(apvts).read(p);
    return p;
}

} // namespace dd
