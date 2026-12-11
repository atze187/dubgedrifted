#include "plugin/ui/SourceScope.h"
#include <cmath>
#include "engine/Sync.h"

namespace dd::ui {

namespace {
constexpr float kPi = 3.14159265f;

// One period of the LFO shapes (index of dd.lfoN.shape) for the position dot.
float lfoCurve(int shape, float ph)
{
    switch (shape)
    {
        case 0: return std::sin(2.0f * kPi * ph);
        case 1: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
        case 2: return 2.0f * ph - 1.0f;
        case 3: return 1.0f - 2.0f * ph;
        case 4: return ph < 0.5f ? 1.0f : -1.0f;
        default: return std::sin(2.0f * kPi * ph);
    }
}

float param(const juce::AudioProcessorValueTreeState& apvts, const juce::String& id)
{
    const auto* v = apvts.getRawParameterValue(id);
    return v != nullptr ? v->load() : 0.0f;
}

double syncedOrRatePeriod(const juce::AudioProcessorValueTreeState& apvts, const juce::String& id)
{
    if (param(apvts, id + "sync") >= 0.5f)
        return syncSeconds(SyncDivision{juce::roundToInt(param(apvts, id + "division"))}, kAssumedBpm);
    const float rate = param(apvts, id + "rate");
    return rate > 0.0f ? 1.0 / static_cast<double>(rate) : 0.0;
}
} // namespace

float meterSourceValue(const Engine::Meter& m, int i)
{
    if (i < 4)
        return m.lfo[i];
    if (i < 8)
        return m.drift[i - 4];
    if (i < 10)
        return m.random[i - 8];
    return m.envelope;
}

void feedSourceScope(ModScope& s, int i, const Engine::Meter& m, const juce::AudioProcessorValueTreeState& apvts, double dt)
{
    s.push(meterSourceValue(m, i));
    if (i < 4)
    {
        const juce::String id = "dd.lfo" + juce::String(i + 1) + ".";
        s.setPeriodSeconds(syncedOrRatePeriod(apvts, id));
        const int shape = juce::roundToInt(param(apvts, id + "shape"));
        if (shape <= 4)
            s.setCurve([shape](float ph) { return lfoCurve(shape, ph); });
        else
            s.setCurve({}); // Random, S&H: no fixed curve, the dot sits on the last value
        s.advance(dt);
    }
    else if (i < 8)
    {
        const auto rate = param(apvts, "dd.drift" + juce::String(i - 3) + ".rate");
        s.setPeriodSeconds(rate > 0.0f ? 1.0 / static_cast<double>(rate) : 0.0);
        s.advance(dt);
    }
    else if (i < 10)
    {
        s.setPeriodSeconds(syncedOrRatePeriod(apvts, "dd.random" + juce::String(i - 7) + "."));
        s.advance(dt);
    }
}

} // namespace dd::ui
