#include "engine/fx/DelayBlock.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
float sanitize(float v, float previous, float lo, float hi)
{
    if (!std::isfinite(v))
        return previous;
    return std::clamp(v, lo, hi);
}
} // namespace

void DelayBlock::prepare(double sampleRate, std::uint32_t seed)
{
    tape_.prepare(sampleRate, seed);
    timeSeconds_ = 0.5f;
    target_ = { 0.0f, 1.0f, 0.0f, 0.0f };
    start_ = cur_ = target_;
    rampPos_ = kRampSamples;
    haveParams_ = false;
}

void DelayBlock::reset()
{
    tape_.reset();
    // Wie nach prepare: der naechste setParams-Aufruf uebernimmt die Werte ohne Rampe,
    // damit reset() wirklich den Anfangszustand herstellt (gleicher Seed => gleiche Ausgabe).
    haveParams_ = false;
    rampPos_ = kRampSamples;
    start_ = cur_ = target_;
}

void DelayBlock::setParams(float timeSeconds, bool sync, SyncDivision div, double bpm,
                           float feedback, float tone01, float wow, float wetDry)
{
    float time = sanitize(timeSeconds, timeSeconds_, 0.001f, TapeDelay::kMaxTimeSeconds);
    if (sync)
    {
        const double s = syncSeconds(div, bpm); // 0 bei bpm <= 0 oder nicht endlich
        if (std::isfinite(s) && s > 0.0)
            time = static_cast<float>(std::min(s, static_cast<double>(TapeDelay::kMaxTimeSeconds)));
    }
    timeSeconds_ = time;

    target_ = {
        sanitize(feedback, target_.feedback, 0.0f, 1.1f),
        sanitize(tone01, target_.tone, 0.0f, 1.0f),
        sanitize(wow, target_.wow, 0.0f, 1.0f),
        sanitize(wetDry, target_.wetDry, 0.0f, 1.0f),
    };
    if (!haveParams_)
    {
        // Erster Aufruf nach prepare: sofort uebernehmen.
        haveParams_ = true;
        start_ = cur_ = target_;
        rampPos_ = kRampSamples;
    }
    else
    {
        start_ = cur_;
        rampPos_ = 0;
    }
    tape_.setParams(timeSeconds_, cur_.feedback, cur_.tone, cur_.wow);
}

void DelayBlock::advanceRamp()
{
    if (rampPos_ >= kRampSamples)
        return;
    ++rampPos_;
    if (rampPos_ >= kRampSamples)
    {
        cur_ = target_; // exakt landen
    }
    else
    {
        const float t = static_cast<float>(rampPos_) / static_cast<float>(kRampSamples);
        cur_.feedback = start_.feedback + (target_.feedback - start_.feedback) * t;
        cur_.tone = start_.tone + (target_.tone - start_.tone) * t;
        cur_.wow = start_.wow + (target_.wow - start_.wow) * t;
        cur_.wetDry = start_.wetDry + (target_.wetDry - start_.wetDry) * t;
    }
    tape_.setParams(timeSeconds_, cur_.feedback, cur_.tone, cur_.wow);
}

void DelayBlock::process(float* l, float* r, int n)
{
    for (int i = 0; i < n; ++i)
    {
        advanceRamp();

        const float dryL = l[i];
        const float dryR = r[i];
        float wetL = 0.0f;
        float wetR = 0.0f;
        tape_.process(dryL, dryR, wetL, wetR);

        const float m = cur_.wetDry;
        if (m >= 1.0f)
        {
            l[i] = wetL;
            r[i] = wetR;
        }
        else if (m > 0.0f)
        {
            l[i] = dryL * (1.0f - m) + wetL * m;
            r[i] = dryR * (1.0f - m) + wetR * m;
        }
        // m == 0: Eingang bleibt unveraendert (bit-identisch)
    }
}

} // namespace dd
