#include "plugin/HostTransport.h"
#include <cmath>

namespace dd {

HostPosition toHostPosition(const juce::Optional<juce::AudioPlayHead::PositionInfo>& position)
{
    HostPosition p;
    if (!position.hasValue())
        return p;
    p.playing = position->getIsPlaying();
    const auto bpm = position->getBpm();
    const auto ppq = position->getPpqPosition();
    const auto seconds = position->getTimeInSeconds();
    if (!bpm.hasValue() || !ppq.hasValue() || !seconds.hasValue())
        return p;
    if (!std::isfinite(*bpm) || *bpm <= 0.0 || !std::isfinite(*ppq) || !std::isfinite(*seconds))
        return p;
    p.time.valid = true;
    p.time.bpm = *bpm;
    p.time.ppqPosition = *ppq;
    p.time.seconds = *seconds;
    return p;
}

HostPosition readHostPosition(juce::AudioPlayHead* playHead)
{
    if (playHead == nullptr)
        return {};
    return toHostPosition(playHead->getPosition());
}

HostTime hostTimeAt(const HostPosition& block, int offset, double sampleRate)
{
    HostTime t = block.time;
    if (!t.valid || !block.playing || offset <= 0 || !(sampleRate > 0.0))
        return t;
    const double k = static_cast<double>(offset);
    t.seconds += k / sampleRate;
    t.ppqPosition += k * t.bpm / 60.0 / sampleRate;
    return t;
}

} // namespace dd
