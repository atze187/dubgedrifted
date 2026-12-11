#include "engine/fx/FdnReverb.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
constexpr std::uint32_t kRngStream = 0x46444E52u; // "FDNR" für Rng::derive
constexpr float kDiffusion = 0.6f;                // feste, leichte Eingangsdiffusion
constexpr float kDampMaxHz = 20000.0f;            // damping 0 (danach weich auf "aus" geblendet)
constexpr float kDampMinHz = 1000.0f;             // damping 1
constexpr float kLn1000 = 6.907755279f;           // -60 dB

float sanitize(float v, float previous, float lo, float hi)
{
    if (!std::isfinite(v))
        return previous;
    return std::clamp(v, lo, hi);
}

// damping 0..1 -> Einpol-Koeffizient. Grenzfrequenz logarithmisch 20 kHz .. 1 kHz; unterhalb von
// damping 0,1 wird zusätzlich auf a = 1 (kein Tiefpass) geblendet, damping 0 ist exakt ungedämpft.
float dampingToA(float damping, double sampleRate)
{
    const float hz = kDampMaxHz * std::pow(kDampMinHz / kDampMaxHz, damping);
    const float a = FdnTank::onePoleA(hz, sampleRate);
    const float open = std::max(0.0f, 1.0f - damping / 0.1f);
    return a + (1.0f - a) * open;
}
} // namespace

void FdnReverb::prepare(double sampleRate, std::uint32_t seed)
{
    sampleRate_ = sampleRate;
    tank_.prepare(sampleRate, seed, kRngStream);
    size_ = 0.5f;
    decay_ = 3.0f;
    damping_ = 0.3f;
    mix_ = 0.0f;
    const float k = -kLn1000 / (decay_ * static_cast<float>(sampleRate));
    const float a = dampingToA(damping_, sampleRate);
    tank_.setSize(size_);
    target_ = { k, a, mix_, FdnTank::normGain(tank_.meanTargetLength(), k, a) };
    start_ = cur_ = target_;
    rampPos_ = kRampSamples;
    haveParams_ = false;
    tank_.reset(); // der erste setParams-Aufruf soll die Größe übernehmen, nicht hingleiten
}

void FdnReverb::reset()
{
    tank_.reset();
    // Wie nach prepare: der nächste setParams-Aufruf übernimmt ohne Rampe.
    haveParams_ = false;
    rampPos_ = kRampSamples;
    start_ = cur_ = target_;
}

void FdnReverb::setParams(float size, float decay, float damping, float mix)
{
    size_ = sanitize(size, size_, 0.0f, 1.0f);
    decay_ = sanitize(decay, decay_, 0.1f, 60.0f);
    damping_ = sanitize(damping, damping_, 0.0f, 1.0f);
    mix_ = sanitize(mix, mix_, 0.0f, 1.0f);
    tank_.setSize(size_);
    const float k = -kLn1000 / (decay_ * static_cast<float>(sampleRate_));
    const float a = dampingToA(damping_, sampleRate_);
    target_ = { k, a, mix_, FdnTank::normGain(tank_.meanTargetLength(), k, a) };
    if (!haveParams_)
    {
        haveParams_ = true;
        start_ = cur_ = target_;
        rampPos_ = kRampSamples;
    }
    else
    {
        start_ = cur_;
        rampPos_ = 0;
    }
}

void FdnReverb::advanceRamp()
{
    if (rampPos_ >= kRampSamples)
        return;
    ++rampPos_;
    if (rampPos_ >= kRampSamples)
    {
        cur_ = target_;
        return;
    }
    const float t = static_cast<float>(rampPos_) / static_cast<float>(kRampSamples);
    cur_.decayK = start_.decayK + (target_.decayK - start_.decayK) * t;
    cur_.dampA = start_.dampA + (target_.dampA - start_.dampA) * t;
    cur_.mix = start_.mix + (target_.mix - start_.mix) * t;
    cur_.wet = start_.wet + (target_.wet - start_.wet) * t;
}

void FdnReverb::process(float* l, float* r, int n)
{
    for (int i = 0; i < n; ++i)
    {
        advanceRamp();
        // Normierung am Tank-Eingang: eine Decay- oder Size-Änderung betrifft nur neu eingespeistes
        // Material, die klingende Fahne springt nicht. mix ist die einzige Verstärkung am Ausgang.
        float wl = 0.0f, wr = 0.0f;
        tank_.process(l[i] * cur_.wet, r[i] * cur_.wet, cur_.decayK, cur_.dampA, kDiffusion, wl, wr);
        l[i] = wl * cur_.mix;
        r[i] = wr * cur_.mix;
    }
}

} // namespace dd
