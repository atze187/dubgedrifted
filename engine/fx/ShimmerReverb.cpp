#include "engine/fx/ShimmerReverb.h"
#include <algorithm>
#include <cmath>
#include "engine/DspMath.h"
#include "engine/Rng.h"

namespace dd {

namespace {
constexpr std::uint32_t kRngStream = 0x53484D52u;  // "SHMR": Tank
constexpr std::uint32_t kPitchStreamR = 0x53485052u; // "SHPR": Seed des rechten Shifters
constexpr float kTankSize = 0.8f;                  // feste Tank-Größe (mittlere Linie ca. 84 ms)
constexpr float kMaxDiffusion = 0.75f;
constexpr float kInjMax = 0.5f;                    // Obergrenze der Einspeisung (tanh-Knie)
// Regelung im Rückweg: das verschobene Signal ist mit den Resonanzen des Tanks korreliert, die
// Schleifenverstärkung kann dort > 1 werden (gemessen: RMS 1,9 bei amount 1, feedback 0,95, nur mit
// tanh). Ein RMS-Hüllkurvenfolger auf dem Tank-Ausgang senkt deshalb die Einspeisung quadratisch
// (Gain = (kRegLevel / RMS)^2), sobald der RMS über kRegLevel steigt; die Schleife pendelt sich dort
// ein statt in die Begrenzung zu laufen.
constexpr float kRegLevel = 0.35f;
constexpr float kRegAttackSec = 0.01f;
constexpr float kRegReleaseSec = 0.2f;                   // Obergrenze der Einspeisung (tanh-Knie)
constexpr float kMinFeedback = 1e-4f;
constexpr float kMinToneHz = 200.0f;
constexpr float kMaxToneHz = 18000.0f;

float sanitize(float v, float previous, float lo, float hi)
{
    if (!std::isfinite(v))
        return previous;
    return std::clamp(v, lo, hi);
}

float flush(float x) { return std::fabs(x) < 1e-20f ? 0.0f : x; }
} // namespace

void ShimmerReverb::prepare(double sampleRate, std::uint32_t seed)
{
    sampleRate_ = sampleRate;
    regAttack_ = onePoleCoeff(kRegAttackSec, sampleRate);
    regRelease_ = onePoleCoeff(kRegReleaseSec, sampleRate);
    tank_.prepare(sampleRate, seed, kRngStream);
    tank_.setSize(kTankSize);
    psL_.prepare(sampleRate, seed);
    psR_.prepare(sampleRate, Rng::derive(seed, kPitchStreamR));
    amount_ = 0.5f;
    mix_ = 0.0f;
    feedback_ = 0.5f;
    semitones_ = 12.0f;
    diffusion_ = 0.7f;
    toneHz_ = 6000.0f;
    haveParams_ = false;
    setParams(amount_, mix_, feedback_, semitones_, diffusion_, toneHz_);
    haveParams_ = false;
    reset();
}

void ShimmerReverb::reset()
{
    tank_.reset();
    tank_.setSize(kTankSize); // feste Größe sofort übernehmen
    psL_.reset();
    psR_.reset();
    injL_ = injR_ = 0.0f;
    toneL_ = toneR_ = 0.0f;
    env_ = 0.0f;
    haveParams_ = false;
    rampPos_ = kRampSamples;
    start_ = cur_ = target_;
    appliedSemitones_ = cur_.semitones;
    psL_.setSemitones(appliedSemitones_);
    psR_.setSemitones(appliedSemitones_);
}

void ShimmerReverb::setParams(float amount, float mix, float feedback, float semitones, float diffusion, float toneHz)
{
    amount_ = sanitize(amount, amount_, 0.0f, 1.0f);
    mix_ = sanitize(mix, mix_, 0.0f, 1.0f);
    feedback_ = sanitize(feedback, feedback_, 0.0f, 0.95f);
    semitones_ = sanitize(semitones, semitones_, -24.0f, 24.0f);
    diffusion_ = sanitize(diffusion, diffusion_, 0.0f, 1.0f);
    const float maxTone = std::min(kMaxToneHz, 0.45f * static_cast<float>(sampleRate_));
    toneHz_ = sanitize(toneHz, toneHz_, kMinToneHz, maxTone);

    // feedback ist der Linien-Gain pro Umlauf bei mittlerer Linienlänge.
    const float meanLen = tank_.meanTargetLength();
    const float k = std::log(std::max(feedback_, kMinFeedback)) / meanLen;
    const float a = FdnTank::onePoleA(toneHz_, sampleRate_);
    target_ = { amount_, mix_, k, a, diffusion_ * kMaxDiffusion, FdnTank::normGain(meanLen, k, a), semitones_ };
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

void ShimmerReverb::advanceRamp()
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
    auto lerp = [t](float a, float b) { return a + (b - a) * t; };
    cur_.amount = lerp(start_.amount, target_.amount);
    cur_.mix = lerp(start_.mix, target_.mix);
    cur_.decayK = lerp(start_.decayK, target_.decayK);
    cur_.dampA = lerp(start_.dampA, target_.dampA);
    cur_.diffusion = lerp(start_.diffusion, target_.diffusion);
    cur_.wet = lerp(start_.wet, target_.wet);
    cur_.semitones = lerp(start_.semitones, target_.semitones);
}

void ShimmerReverb::process(float* l, float* r, int n)
{
    for (int i = 0; i < n; ++i)
    {
        advanceRamp();
        if (cur_.semitones != appliedSemitones_)
        {
            appliedSemitones_ = cur_.semitones;
            psL_.setSemitones(appliedSemitones_);
            psR_.setSemitones(appliedSemitones_);
        }

        float tl = 0.0f, tr = 0.0f;
        tank_.process(l[i] + injL_, r[i] + injR_, cur_.decayK, cur_.dampA, cur_.diffusion, tl, tr);
        const float yl = tl * cur_.wet;
        const float yr = tr * cur_.wet;

        // Rückweg: Pitch Shift -> Tone-Tiefpass -> Amount -> weiche Begrenzung
        // Mittleres Quadrat des Tank-Ausgangs (Attack/Release), Regelung quadratisch über kRegLevel.
        const float power = 0.5f * (yl * yl + yr * yr);
        env_ = flush(env_ + (power > env_ ? regAttack_ : regRelease_) * (power - env_));
        const float reg = env_ > kRegLevel * kRegLevel ? (kRegLevel * kRegLevel) / env_ : 1.0f;
        const float sl = psL_.processSample(yl);
        const float sr = psR_.processSample(yr);
        toneL_ = flush(toneL_ + cur_.dampA * (sl - toneL_));
        toneR_ = flush(toneR_ + cur_.dampA * (sr - toneR_));
        const float gain = cur_.amount * reg;
        injL_ = flush(kInjMax * std::tanh(gain * toneL_ / kInjMax));
        injR_ = flush(kInjMax * std::tanh(gain * toneR_ / kInjMax));

        l[i] = yl * cur_.mix;
        r[i] = yr * cur_.mix;
    }
}

} // namespace dd
