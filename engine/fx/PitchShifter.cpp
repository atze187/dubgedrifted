#include "engine/fx/PitchShifter.h"
#include <algorithm>
#include <cmath>
#include "engine/DspMath.h"
#include "engine/Rng.h"

namespace dd {

namespace {
constexpr float kWindowSec = 0.04f;               // Grain-Fenster
constexpr float kMinDelay = 2.0f;                 // Abstand zum Schreibzeiger (kubische Interpolation)
constexpr float kSeedSpread = 0.05f;              // Start-Versatz der Grains aus dem Seed (+-)
constexpr std::uint32_t kRngStream = 0x50534846u; // "PSHF" für Rng::derive
} // namespace

void PitchShifter::prepare(double sampleRate, std::uint32_t seed)
{
    window_ = std::max(64.0f, std::round(kWindowSec * static_cast<float>(sampleRate)));
    const auto need = static_cast<std::size_t>(window_ + kMinDelay) + 8;
    std::size_t size = 1;
    while (size < need)
        size <<= 1;
    mask_ = size - 1;
    buf_.assign(size, 0.0f);
    Rng rng(Rng::derive(seed, kRngStream));
    phaseInit_ = 0.5f + kSeedSpread * rng.nextBipolar();
    setSemitones(semitones_);
    reset();
}

void PitchShifter::reset()
{
    std::fill(buf_.begin(), buf_.end(), 0.0f);
    write_ = 0;
    phase_ = phaseInit_;
}

void PitchShifter::setSemitones(float semitones)
{
    if (std::isfinite(semitones))
        semitones_ = std::clamp(semitones, -24.0f, 24.0f);
    step_ = (semitonesToRatio(semitones_) - 1.0f) / window_;
}

float PitchShifter::read(float delaySamples) const
{
    const auto di = static_cast<std::size_t>(delaySamples);
    const float frac = delaySamples - static_cast<float>(di);
    const std::size_t i0 = (write_ - di) & mask_;
    const float xm1 = buf_[(i0 + 1) & mask_]; // ein Sample neuer
    const float x0 = buf_[i0];
    const float x1 = buf_[(i0 - 1) & mask_];  // ein Sample älter
    const float x2 = buf_[(i0 - 2) & mask_];
    return cubicInterp(xm1, x0, x1, x2, frac);
}

float PitchShifter::processSample(float x)
{
    buf_[write_] = x;
    float p2 = phase_ + 0.5f;
    if (p2 >= 1.0f)
        p2 -= 1.0f;
    const float y1 = read(kMinDelay + phase_ * window_);
    const float y2 = read(kMinDelay + p2 * window_);
    const float w1 = 0.5f - 0.5f * std::cos(kTwoPi * phase_); // sin^2(pi p), Partner: cos^2 = 1 - w1
    const float out = w1 * y1 + (1.0f - w1) * y2;

    // Verzögerung sinkt bei ratio > 1 (Lesezeiger schneller als Schreibzeiger) und umgekehrt.
    phase_ -= step_;
    if (phase_ < 0.0f)
        phase_ += 1.0f;
    else if (phase_ >= 1.0f)
        phase_ -= 1.0f;
    write_ = (write_ + 1) & mask_;
    return out;
}

void PitchShifter::process(const float* in, float* out, int n)
{
    for (int i = 0; i < n; ++i)
        out[i] = processSample(in[i]);
}

} // namespace dd
