#pragma once
#include <functional>
#include <optional>
#include <juce_core/juce_core.h>

namespace dd::ui {

// How a parameter's value is shown and typed in its slider's text box. The kind of every parameter comes
// from one table keyed by the parameter id (digits of the group dropped: "dd.osc3.pan" -> "osc.pan");
// parameters without an entry fall back on their unit label.
enum class DisplayKind
{
    Plain,         // two decimals, the unit label appended
    Percent,       // 0..1 shown as "40 %"
    SignedPercent, // -1..1 shown as "-40 %" / "+40 %"
    Pan,           // -1..1 shown as "L40" / "C" / "R40"
    Frequency,     // Hz: "850 Hz", "20.0 kHz"
    Rate,          // low Hz (LFO, drift, random rates): "0.110 Hz"
    Seconds,       // "250 ms", "1.25 s"
    Cents,         // "+25 ct"
    Semitones,     // "+12 st" (one decimal when the parameter is not stepped)
    Decibels,      // "-6.0 dB"
    Bits,          // "12.0 bit"
    Factor,        // "8.0x"
    Decimal2       // "0.35"
};

struct SliderText
{
    std::function<juce::String(double)> toText;
    // nullopt: the text holds no number (the slider keeps its value).
    std::function<std::optional<double>(const juce::String&)> fromText;
};

DisplayKind displayKindFor(const juce::String& paramId, const juce::String& unitLabel);
// interval: step of the parameter's range (0 = continuous); only the Semitones kind looks at it.
SliderText sliderTextFor(DisplayKind kind, const juce::String& unitLabel, float interval);

} // namespace dd::ui
