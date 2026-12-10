#pragma once
#include <array>
#include <cmath>
#include "engine/DspMath.h"
#include "engine/Oscillator.h"

namespace dd {

struct MixerChannel
{
    float level = 1.0f;
    float pan = 0.0f; // -1..1
    bool mute = false;
};

// Equal-power pan: left gain cos, right gain sin of (pan+1)*pi/4 (centre = 0.707 per side).
inline Stereo mixChannels(const std::array<Stereo, 4>& in, const std::array<MixerChannel, 4>& ch)
{
    Stereo out;
    for (std::size_t i = 0; i < 4; ++i)
    {
        if (ch[i].mute)
            continue;
        const float p = ch[i].pan < -1.0f ? -1.0f : (ch[i].pan > 1.0f ? 1.0f : ch[i].pan);
        const float angle = (p + 1.0f) * 0.25f * kPi;
        out.l += in[i].l * ch[i].level * std::cos(angle);
        out.r += in[i].r * ch[i].level * std::sin(angle);
    }
    return out;
}

} // namespace dd
