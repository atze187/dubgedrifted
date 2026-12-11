#include "engine/RandomSource.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
float sane(float v, float lo, float hi, float previous)
{
    return std::isfinite(v) ? std::clamp(v, lo, hi) : previous;
}
} // namespace

void RandomSource::prepare(double sampleRate, std::uint32_t seed)
{
    sr_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    slewCoeffTime_ = -1.0f; // Koeffizient haengt von der Samplerate ab
    rng_ = Rng(Rng::derive(seed, 0x5253u));
    phase_ = 0.0;
    value_ = rng_.nextBipolar();
    target_ = value_;
}

void RandomSource::setParams(bool slew, float rateHz, bool tempoSync, SyncDivision div, float slewTime)
{
    slew_ = slew;
    tempoSync_ = tempoSync;
    rateHz_ = sane(rateHz, kMinRateHz, kMaxRateHz, rateHz_);
    slewTime_ = sane(slewTime, kMinSlewTime, kMaxSlewTime, slewTime_);
    div_ = div;
}

void RandomSource::drawNext() { target_ = rng_.nextBipolar(); }

void RandomSource::trigger()
{
    drawNext();
    phase_ = 0.0;
    if (!slew_)
        value_ = target_; // S&H: Wert wirkt sofort, Slew gleitet im naechsten process()
}

float RandomSource::process(double bpm)
{
    // Tempo Sync braucht ein gueltiges Tempo, sonst laeuft die freie Rate weiter.
    double rate = rateHz_;
    if (tempoSync_)
    {
        const double period = syncSeconds(div_, bpm);
        if (period > 0.0 && std::isfinite(period))
            rate = 1.0 / period;
    }
    rate = std::clamp(rate, 1e-4, 0.5 * sr_); // hoechstens ein Tick alle zwei Samples

    phase_ += rate / sr_;
    if (phase_ >= 1.0)
    {
        phase_ -= std::floor(phase_);
        drawNext();
        if (!slew_)
            value_ = target_;
    }
    if (slew_)
    {
        if (slewTime_ != slewCoeffTime_)
        {
            slewCoeffTime_ = slewTime_;
            slewCoeff_ = 1.0 - std::exp(-1.0 / (static_cast<double>(slewTime_) * sr_));
        }
        value_ += static_cast<float>(slewCoeff_ * static_cast<double>(target_ - value_));
    }
    return value_;
}

} // namespace dd
