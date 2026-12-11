#include "engine/fx/Bitcrush.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
// Mid-Tread-Quantisierung: 0 bleibt exakt 0, 1 Bit ergibt {-1, 0, +1}.
float quantize(float x, float half)
{
    return std::clamp(std::round(x * half), -half, half) / half;
}

float crushOne(float held, float half0, float half1, float frac)
{
    const float q0 = quantize(held, half0);
    const float q1 = quantize(held, half1);
    return q0 + frac * (q1 - q0);
}
} // namespace

void Bitcrush::reset()
{
    phase_ = 0.0;
    heldL_ = heldR_ = 0.0f;
}

void Bitcrush::process(float& l, float& r, float bits, float holdSamples, float crushMix)
{
    const float rate = std::clamp(holdSamples, 1.0f, 64.0f);
    if (phase_ <= 0.0)
    {
        heldL_ = std::isfinite(l) ? l : 0.0f;
        heldR_ = std::isfinite(r) ? r : 0.0f;
        phase_ += static_cast<double>(rate);
    }
    phase_ -= 1.0;

    if (crushMix <= 0.0f)
        return; // Eingang unberührt

    // Bit-Tiefe b in [1,16]: Überblendung der ganzzahligen Tiefen floor(b) und floor(b)+1.
    const float b = std::clamp(bits, 1.0f, 16.0f);
    if (b != cachedBits_)
    {
        cachedBits_ = b;
        const float bf = std::min(std::floor(b), 15.0f);
        frac_ = b - bf;
        half0_ = std::exp2(bf - 1.0f); // 2^bits / 2
        half1_ = std::exp2(bf);
    }
    const float frac = frac_;
    const float half0 = half0_;
    const float half1 = half1_;
    const float wetL = crushOne(heldL_, half0, half1, frac);
    const float wetR = crushOne(heldR_, half0, half1, frac);
    if (crushMix >= 1.0f)
    {
        l = wetL;
        r = wetR;
    }
    else
    {
        l += crushMix * (wetL - l);
        r += crushMix * (wetR - r);
    }
}

} // namespace dd
