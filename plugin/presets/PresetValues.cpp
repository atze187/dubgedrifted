#include "plugin/presets/PresetValues.h"
#include <algorithm>
#include <cmath>
#include "plugin/ParameterLayout.h"

namespace dd {

Preset capturePreset(const juce::AudioProcessorValueTreeState& apvts, const PluginState& state,
                     const juce::String& name, Category category, const juce::StringArray& tags,
                     const juce::String& author, const juce::String& description)
{
    Preset preset;
    preset.name = name;
    preset.category = category;
    preset.tags = tags;
    preset.author = author;
    preset.description = description;
    preset.state = state;

    auto* params = new juce::DynamicObject();
    preset.parameters = juce::var(params);
    for (const auto& id : parameterIds())
    {
        auto* p = apvts.getParameter(id);
        if (p == nullptr)
            continue;
        if (dynamic_cast<juce::AudioParameterBool*>(p) != nullptr)
            params->setProperty(juce::Identifier(id), p->getValue() >= 0.5f);
        else
            params->setProperty(juce::Identifier(id), static_cast<double>(p->convertFrom0to1(p->getValue())));
    }
    for (int i = 0; i < kNumAutomatableSlots; ++i)
        if (auto* p = apvts.getParameter(slotAmountId(i)))
            preset.state.slots[static_cast<std::size_t>(i)].amount = p->convertFrom0to1(p->getValue());
    return sanitizePreset(std::move(preset));
}

void applyPresetValues(juce::AudioProcessorValueTreeState& apvts, const Preset& preset)
{
    auto* listed = preset.parameters.getDynamicObject();
    // Jeder Parameter des Layouts bekommt einen Wert: den genannten (geklemmt) oder seinen Standard.
    // Ein Preset ist ein vollständiger Schnappschuss, ein lückenhaftes oder teilweise ungültiges
    // (NaN, falscher Typ, zu lange ID) darf keine Reste des vorherigen Klangs übrig lassen.
    for (const auto& id : parameterIds())
    {
        auto* p = apvts.getParameter(id);
        if (p == nullptr)
            continue;

        float normalised = p->getDefaultValue();
        if (listed != nullptr && listed->hasProperty(juce::Identifier(id)))
        {
            const auto& entry = listed->getProperty(juce::Identifier(id));
            double value = 0.0;
            bool valid = true;
            if (entry.isBool())
                value = static_cast<bool>(entry) ? 1.0 : 0.0;
            else if (entry.isDouble() || entry.isInt() || entry.isInt64())
                value = static_cast<double>(entry);
            else
                valid = false;
            if (valid && std::isfinite(value))
            {
                const auto range = p->getNormalisableRange();
                const auto clamped = std::clamp(value, static_cast<double>(range.start), static_cast<double>(range.end));
                normalised = p->convertTo0to1(static_cast<float>(clamped));
            }
        }
        p->beginChangeGesture();
        p->setValueNotifyingHost(normalised);
        p->endChangeGesture();
    }
}

} // namespace dd
