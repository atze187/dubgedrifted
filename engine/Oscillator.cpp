#include "engine/Oscillator.h"
#include <algorithm>
#include <array>
#include <cmath>
#include "engine/DspMath.h"

namespace dd {

namespace {
// Kernel order of the band-limited step (B-spline of order kOrder, support kOrder samples).
constexpr int kOrder = 8;
constexpr double kHalf = kOrder / 2.0;

// CDF of the B-spline kernel for u in [-kHalf, 0].
double bsplineCdf(double u)
{
    constexpr double binom[kOrder + 1] = {1, 8, 28, 56, 70, 56, 28, 8, 1};
    constexpr double factorial = 40320.0; // 8!
    double sum = 0.0;
    for (int k = 0; k <= kOrder; ++k)
    {
        const double x = u + kHalf - k;
        if (x <= 0.0)
            break;
        const double sign = (k & 1) ? -1.0 : 1.0;
        sum += sign * binom[k] * std::pow(x, kOrder);
    }
    return sum / factorial;
}

// Table of the kernel CDF on [-kHalf, 0], built once at load time (no per-sample pow).
constexpr int kTableSize = 4096;
struct CdfTable
{
    std::array<float, kTableSize + 2> v{};
    CdfTable()
    {
        for (int i = 0; i <= kTableSize; ++i)
            v[static_cast<std::size_t>(i)] = static_cast<float>(bsplineCdf(-kHalf + kHalf * i / kTableSize));
        v[kTableSize + 1] = v[kTableSize];
    }
};
const CdfTable kCdf;

// Residual of a unit step band-limited with the kernel above; u = distance to the
// discontinuity in samples (negative before it).
float blepResidual(float u)
{
    constexpr float half = static_cast<float>(kHalf);
    if (u <= -half || u >= half)
        return 0.0f;
    const float a = u < 0.0f ? u : -u;
    const float pos = (a + half) * (static_cast<float>(kTableSize) / half);
    const int i = static_cast<int>(pos);
    const float fr = pos - static_cast<float>(i);
    const float c = kCdf.v[static_cast<std::size_t>(i)] + fr * (kCdf.v[static_cast<std::size_t>(i) + 1] - kCdf.v[static_cast<std::size_t>(i)]);
    return u < 0.0f ? c : -c;
}

// Correction for a step of size 2 at phase 0 (high-order PolyBLEP). The plain 2-point
// version only reaches about -22 dB alias suppression at 5 kHz / 48 kHz, 4-point -30 dB.
float polyBlep(float t, float dt)
{
    constexpr float support = static_cast<float>(kHalf);
    float c = 0.0f;
    if (t < support * dt)
        c += blepResidual(t / dt);
    if (t > 1.0f - support * dt)
        c += blepResidual((t - 1.0f) / dt);
    return 2.0f * c;
}

float sineW(float p) { return std::sin(kTwoPi * p); }
float triW(float p) { return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p; }
float squareNaive(float p) { return p < 0.5f ? 1.0f : -1.0f; }
float polyBlepHalf(float p, float dt)
{
    float t2 = p + 0.5f;
    if (t2 >= 1.0f)
        t2 -= 1.0f;
    return polyBlep(t2, dt);
}

float shapedWave(float shape, float p, float dt)
{
    const float s = std::clamp(shape, 0.0f, 1.0f) * 3.0f;
    const int seg = std::min(static_cast<int>(s), 2);
    const float f = s - static_cast<float>(seg);
    if (seg == 0)
    {
        const float sn = sineW(p);
        return sn + f * (triW(p) - sn);
    }
    const float b0 = polyBlep(p, dt); // shared by saw and square
    const float saw = 2.0f * p - 1.0f - b0;
    if (seg == 1)
    {
        const float tr = triW(p);
        return tr + f * (saw - tr);
    }
    const float square = squareNaive(p) + b0 - polyBlepHalf(p, dt);
    return saw + f * (square - saw);
}
} // namespace

void Oscillator::prepare(double sampleRate, std::uint32_t seed)
{
    sampleRate_ = sampleRate;
    phase_ = 0.0;
    rngL_ = Rng(Rng::derive(seed, 0));
    rngR_ = Rng(Rng::derive(seed, 1));
    lpL_ = lpR_ = 0.0f;
}

void Oscillator::setPhaseOffset(float radians)
{
    offset_ = static_cast<double>(std::clamp(radians, 0.0f, kMaxPhaseOffset)) / (2.0 * 3.14159265358979323846);
}

Stereo Oscillator::process(Waveform base, float shape, float freqHz)
{
    const double dtD = std::clamp(static_cast<double>(freqHz) / sampleRate_, 0.0, 0.5);
    const float dt = static_cast<float>(dtD);
    Stereo out;

    if (base == Waveform::Noise)
    {
        const float c = std::clamp(shape, 0.0f, 1.0f);
        const float a = 0.01f + 0.99f * c * c; // 0 = dark, 1 = white
        lpL_ += a * (rngL_.nextBipolar() - lpL_);
        lpR_ += a * (rngR_.nextBipolar() - lpR_);
        out.l = lpL_;
        out.r = lpR_;
    }
    else
    {
        double pr = phase_ + offset_;
        pr -= std::floor(pr);
        // A double just below 1 can round up to 1.0f, which would land on the wrong side of
        // the discontinuity (a full-scale glitch once per cycle), so wrap after the cast.
        const float pl = static_cast<float>(phase_);
        const float prf = static_cast<float>(pr);
        out.l = shapedWave(shape, pl >= 1.0f ? 0.0f : pl, dt);
        // Ohne Phasenversatz ist prf == pl, rechts also exakt gleich links.
        out.r = prf == pl ? out.l : shapedWave(shape, prf >= 1.0f ? 0.0f : prf, dt);
    }

    phase_ += dtD;
    if (phase_ >= 1.0)
        phase_ -= 1.0;
    return out;
}

} // namespace dd
