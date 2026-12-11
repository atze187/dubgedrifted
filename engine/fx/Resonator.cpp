#include "engine/fx/Resonator.h"
#include <algorithm>
#include <cmath>

namespace dd {

void Resonator::prepare(double sampleRate)
{
    const int needed = static_cast<int>(std::ceil(sampleRate / static_cast<double>(kMinFreqHz))) + 4;
    int size = 8;
    while (size < needed)
        size <<= 1;
    buf_.assign(static_cast<std::size_t>(size), 0.0f);
    mask_ = size - 1;
    maxDelay_ = static_cast<float>(size - 3);
    w_ = 0;
}

void Resonator::reset()
{
    std::fill(buf_.begin(), buf_.end(), 0.0f);
    w_ = 0;
}

float Resonator::process(float x, float delaySamples, float feedback)
{
    const float d = std::clamp(delaySamples, 2.0f, maxDelay_);
    const int i0 = static_cast<int>(d);
    const float frac = d - static_cast<float>(i0);
    const float a = buf_[static_cast<std::size_t>((w_ - i0) & mask_)];
    const float b = buf_[static_cast<std::size_t>((w_ - i0 - 1) & mask_)];
    const float delayed = a + frac * (b - a);

    const float fb = std::clamp(feedback, 0.0f, 0.98f);
    const float y = x + fb * delayed;
    // Denormale im Ausklang abschneiden (nur im Speicher, der Ausgang bleibt unberührt).
    buf_[static_cast<std::size_t>(w_)] = std::abs(y) < 1.0e-20f ? 0.0f : y;
    w_ = (w_ + 1) & mask_;
    if (fb <= 0.0f)
        return x; // bit-genau transparent
    return y * (1.0f - fb);
}

} // namespace dd
