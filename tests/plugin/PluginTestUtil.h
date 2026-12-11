#pragma once
#include <cmath>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

namespace ddtest {

// Playhead mit frei setzbarer Position (Tests).
class FakePlayHead : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> position;
    juce::Optional<PositionInfo> getPosition() const override { return position; }

    // Laufender Transport bei sample (Samplerate sr, Tempo bpm).
    void playingAt(long long sample, double sr, double bpm)
    {
        PositionInfo p;
        p.setIsPlaying(true);
        p.setBpm(bpm);
        p.setTimeInSamples(sample);
        p.setTimeInSeconds(static_cast<double>(sample) / sr);
        p.setPpqPosition(static_cast<double>(sample) / sr * bpm / 60.0);
        position = p;
    }
};

struct Rendered
{
    std::vector<float> l, r;

    void append(const juce::AudioBuffer<float>& b)
    {
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            l.push_back(b.getSample(0, i));
            r.push_back(b.getSample(1, i));
        }
    }
    double rms() const
    {
        double s = 0.0;
        for (std::size_t i = 0; i < l.size(); ++i)
            s += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
        return l.empty() ? 0.0 : std::sqrt(s / static_cast<double>(2 * l.size()));
    }
    bool allFinite() const
    {
        for (std::size_t i = 0; i < l.size(); ++i)
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
                return false;
        return true;
    }
};

inline void setParam(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    auto* p = apvts.getParameter(id);
    if (p != nullptr)
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

} // namespace ddtest
