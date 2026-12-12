#include "plugin/ui/ParamText.h"
#include <array>
#include <cmath>
#include <cstring>

namespace dd::ui {

namespace {

struct Entry
{
    const char* key;
    DisplayKind kind;
};

using K = DisplayKind;
const std::array kTable = {
    Entry{"osc.shape", K::SignedPercent}, Entry{"osc.semitones", K::Semitones}, Entry{"osc.cents", K::Cents},
    Entry{"osc.level", K::Percent}, Entry{"osc.pan", K::Pan}, Entry{"osc.width", K::Percent},
    Entry{"env.attack", K::Seconds}, Entry{"env.hold", K::Seconds}, Entry{"env.decay", K::Seconds},
    Entry{"env.sustain", K::Percent}, Entry{"env.release", K::Seconds},
    Entry{"lfo.rate", K::Rate}, Entry{"lfo.depth", K::Percent}, Entry{"lfo.phase", K::Percent},
    Entry{"lfo.rateDrift", K::Percent}, Entry{"lfo.depthDrift", K::Percent}, Entry{"lfo.shapeDrift", K::Percent},
    Entry{"drift.rate", K::Rate}, Entry{"drift.range", K::Percent}, Entry{"drift.smoothing", K::Percent},
    Entry{"random.rate", K::Rate}, Entry{"random.slewTime", K::Seconds},
    Entry{"filter.cutoff", K::Frequency}, Entry{"filter.resonance", K::Decimal2}, Entry{"filter.type", K::Percent},
    Entry{"filter.drive", K::Percent}, Entry{"filter.mix", K::Percent},
    Entry{"texture.saturation", K::Percent}, Entry{"texture.resonatorFreq", K::Frequency},
    Entry{"texture.resonatorFeedback", K::Percent}, Entry{"texture.bitDepth", K::Bits},
    Entry{"texture.crushRate", K::Factor}, Entry{"texture.crushMix", K::Percent}, Entry{"texture.mix", K::Percent},
    Entry{"delay.time", K::Seconds}, Entry{"delay.feedback", K::Percent}, Entry{"delay.tone", K::Percent},
    Entry{"delay.wow", K::Percent}, Entry{"delay.mix", K::Percent},
    Entry{"reverb.size", K::Percent}, Entry{"reverb.decay", K::Seconds}, Entry{"reverb.damping", K::Percent},
    Entry{"reverb.mix", K::Percent},
    Entry{"shimmer.amount", K::Percent}, Entry{"shimmer.mix", K::Percent}, Entry{"shimmer.feedback", K::Percent},
    Entry{"shimmer.pitch", K::Semitones}, Entry{"shimmer.diffusion", K::Percent}, Entry{"shimmer.tone", K::Frequency},
    Entry{"output.pan", K::Pan}, Entry{"output.width", K::Percent}, Entry{"output.volume", K::Decibels},
};

// "dd.osc3.pan" -> "osc.pan"
juce::String keyOf(const juce::String& id)
{
    auto parts = juce::StringArray::fromTokens(id, ".", "");
    if (parts.size() < 3)
        return id;
    auto group = parts[1];
    while (group.isNotEmpty() && juce::CharacterFunctions::isDigit(group.getLastCharacter()))
        group = group.dropLastCharacters(1);
    return group + "." + parts[2];
}

struct Parsed
{
    double number = 0.0;
    juce::String suffix; // lower case, trimmed
};

std::optional<Parsed> parse(const juce::String& text)
{
    const auto t = text.trim();
    int i = 0;
    const int n = t.length();
    // skip a leading letter prefix only through the callers (pan); here the number must come first
    const int start = i;
    if (i < n && (t[i] == '+' || t[i] == '-'))
        ++i;
    int digits = 0;
    while (i < n && juce::CharacterFunctions::isDigit(t[i]))
        ++i, ++digits;
    if (i < n && (t[i] == '.' || t[i] == ','))
    {
        ++i;
        while (i < n && juce::CharacterFunctions::isDigit(t[i]))
            ++i, ++digits;
    }
    if (digits == 0)
        return std::nullopt;
    auto number = t.substring(start, i).replaceCharacter(',', '.').getDoubleValue();
    return Parsed{number, t.substring(i).trim().toLowerCase()};
}

juce::String signedInt(double v, const char* unit)
{
    const int r = juce::roundToInt(v);
    return (r >= 0 ? "+" : "") + juce::String(r) + " " + unit;
}

juce::String fixed(double v, int decimals)
{
    auto s = juce::String(v, decimals);
    if (s.containsOnly("-0.") && s.startsWithChar('-')) // "-0.0" -> "0.0"
        s = s.substring(1);
    return s;
}

} // namespace

DisplayKind displayKindFor(const juce::String& paramId, const juce::String& unitLabel)
{
    const auto key = keyOf(paramId);
    for (const auto& e : kTable)
        if (key == e.key)
            return e.kind;
    if (unitLabel == "Hz")
        return K::Frequency;
    if (unitLabel == "s")
        return K::Seconds;
    if (unitLabel == "dB")
        return K::Decibels;
    if (unitLabel == "st")
        return K::Semitones;
    if (unitLabel == "ct")
        return K::Cents;
    if (unitLabel == "bit")
        return K::Bits;
    return K::Plain;
}

SliderText sliderTextFor(DisplayKind kind, const juce::String& unitLabel, float interval)
{
    SliderText t;
    switch (kind)
    {
    case K::Percent:
    case K::SignedPercent:
        t.toText = [signedKind = kind == K::SignedPercent](double v) {
            const int p = juce::roundToInt(v * 100.0);
            return (signedKind && p > 0 ? "+" : "") + juce::String(p) + " %";
        };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->number / 100.0;
            return std::nullopt;
        };
        break;
    case K::Pan:
        t.toText = [](double v) {
            const int p = juce::roundToInt(v * 100.0);
            return p == 0 ? juce::String("C") : (p < 0 ? "L" : "R") + juce::String(std::abs(p));
        };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            const auto txt = s.trim();
            if (txt.isEmpty())
                return std::nullopt;
            const auto first = juce::CharacterFunctions::toLowerCase(txt[0]);
            if (first == 'c')
                return 0.0;
            if (first == 'l' || first == 'r')
            {
                const auto p = parse(txt.substring(1));
                return p ? std::optional<double>((first == 'l' ? -1.0 : 1.0) * std::abs(p->number) / 100.0) : std::nullopt;
            }
            if (const auto p = parse(txt))
                return p->number / 100.0; // plain "-40" = 40 left
            return std::nullopt;
        };
        break;
    case K::Frequency:
        t.toText = [](double v) {
            if (v >= 999.5)
            {
                const double k = v / 1000.0;
                return juce::String(k, k >= 9.995 ? 1 : 2) + " kHz";
            }
            return juce::String(v, v < 99.95 ? 1 : 0) + " Hz";
        };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->suffix.startsWith("k") ? p->number * 1000.0 : p->number;
            return std::nullopt;
        };
        break;
    case K::Rate:
        t.toText = [](double v) { return juce::String(v, v < 0.9995 ? 3 : (v < 9.995 ? 2 : 1)) + " Hz"; };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->suffix.startsWith("k") ? p->number * 1000.0 : (p->suffix.startsWith("m") ? p->number / 1000.0 : p->number);
            return std::nullopt;
        };
        break;
    case K::Seconds:
        t.toText = [](double v) {
            if (v < 0.9995)
            {
                const double ms = v * 1000.0;
                return juce::String(ms, ms < 9.995 ? 1 : 0) + " ms";
            }
            return juce::String(v, v < 9.995 ? 2 : 1) + " s";
        };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->suffix.startsWith("ms") ? p->number / 1000.0 : p->number;
            return std::nullopt;
        };
        break;
    case K::Cents:
        t.toText = [](double v) { return signedInt(v, "ct"); };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->number;
            return std::nullopt;
        };
        break;
    case K::Semitones:
        t.toText = [stepped = interval >= 1.0f](double v) {
            return stepped ? signedInt(v, "st") : (v >= 0.05 ? "+" : "") + fixed(v, 1) + " st";
        };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->number;
            return std::nullopt;
        };
        break;
    case K::Decibels:
        t.toText = [](double v) { return fixed(v, 1) + " dB"; };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (s.containsIgnoreCase("inf"))
                return -1.0e9; // clamped to the range minimum by the slider
            if (const auto p = parse(s))
                return p->number;
            return std::nullopt;
        };
        break;
    case K::Bits:
        t.toText = [](double v) { return fixed(v, 1) + " bit"; };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->number;
            return std::nullopt;
        };
        break;
    case K::Factor:
        t.toText = [](double v) { return fixed(v, 1) + "x"; };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->number;
            return std::nullopt;
        };
        break;
    case K::Decimal2:
    case K::Plain:
        t.toText = [unit = kind == K::Plain ? unitLabel : juce::String()](double v) {
            return unit.isEmpty() ? fixed(v, 2) : fixed(v, 2) + " " + unit;
        };
        t.fromText = [](const juce::String& s) -> std::optional<double> {
            if (const auto p = parse(s))
                return p->number;
            return std::nullopt;
        };
        break;
    }
    return t;
}

} // namespace dd::ui
