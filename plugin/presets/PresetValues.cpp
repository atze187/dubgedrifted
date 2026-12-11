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
    auto* params = preset.parameters.getDynamicObject();
    if (params == nullptr)
        return;
    for (const auto& entry : params->getProperties())
    {
        auto* p = apvts.getParameter(entry.name.toString());
        if (p == nullptr)
            continue;
        double value = 0.0;
        if (entry.value.isBool())
            value = static_cast<bool>(entry.value) ? 1.0 : 0.0;
        else if (entry.value.isDouble() || entry.value.isInt() || entry.value.isInt64())
            value = static_cast<double>(entry.value);
        else
            continue;
        if (!std::isfinite(value))
            continue;
        const auto range = p->getNormalisableRange();
        const auto clamped = std::clamp(value, static_cast<double>(range.start), static_cast<double>(range.end));
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(clamped)));
        p->endChangeGesture();
    }
}

} // namespace dd
