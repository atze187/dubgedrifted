#include "engine/Drift.h"
#include "engine/RandomWalk.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
constexpr double kTwoPiD = 6.283185307179586476925;
// tanh-Steilheit: Random Walk (Std 0,5) -> strikt innerhalb -1..+1. Bei 1,5 liegen nur rund
// 1,5 % der Zeit ueber 95 % des Bereichs, der Wert klebt also nicht an den Raendern.
constexpr double kShaping = 1.5;
constexpr double kMaxSmoothingSlowdown = 10.0; // smoothing 1 = Grenzfrequenz um diesen Faktor tiefer

float sane(float v, float lo, float hi, float previous)
{
    return std::isfinite(v) ? std::clamp(v, lo, hi) : previous;
}
} // namespace

void Drift::prepare(double sampleRate, std::uint32_t seed)
{
    sr_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    rng_ = Rng(Rng::derive(seed, 0x4452u)); // eigener Strom pro Seed
    walk_ = {0.0, 0.0, 0.0};
    dirty_ = true;
}

void Drift::setParams(float rateHz, float range, float smoothing)
{
    const float r = sane(rateHz, kMinRateHz, kMaxRateHz, rateHz_);
    const float g = sane(range, 0.0f, 1.0f, range_);
    const float s = sane(smoothing, 0.0f, 1.0f, smoothing_);
    if (r != rateHz_ || s != smoothing_)
        dirty_ = true;
    rateHz_ = r;
    range_ = g;
    smoothing_ = s;
}

void Drift::updateFilter()
{
    const double fc = static_cast<double>(rateHz_) * std::pow(kMaxSmoothingSlowdown, -static_cast<double>(smoothing_));
    coeff_ = std::min(1.0, 1.0 - std::exp(-kTwoPiD * fc / sr_));
    gain_ = randomWalkGain(coeff_);
    dirty_ = false;
}

float Drift::process()
{
    if (dirty_)
        updateFilter();
    // Das Rauschen laeuft immer, auch bei range 0: der Zufallsstrom haengt nicht von den Reglern ab.
    const double x = static_cast<double>(rng_.nextBipolar()) * gain_;
    const double w = cascade3(walk_, coeff_, x);
    return static_cast<float>(static_cast<double>(range_) * std::tanh(kShaping * w));
}

} // namespace dd
