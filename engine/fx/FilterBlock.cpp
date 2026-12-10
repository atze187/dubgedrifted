#include "engine/fx/FilterBlock.h"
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

void FilterBlock::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    filter_.prepare(sampleRate);
    target_ = { 20000.0f, 0.0f, 0.0f, 0.0f, 1.0f };
    start_ = cur_ = target_;
    rampPos_ = kRampSamples;
    haveParams_ = false;
}

void FilterBlock::reset()
{
    filter_.reset();
}

void FilterBlock::setParams(float cutoffHz, float resonance, float type, float drive, float mix)
{
    const float maxHz = 0.49f * static_cast<float>(sampleRate_);
    target_ = {
        sanitize(cutoffHz, target_.cutoff, 20.0f, maxHz),
        sanitize(resonance, target_.resonance, 0.0f, 1.0f),
        sanitize(type, target_.type, 0.0f, 1.0f),
        sanitize(drive, target_.drive, 0.0f, 1.0f),
        sanitize(mix, target_.mix, 0.0f, 1.0f),
    };
    if (!haveParams_)
    {
        // Erster Aufruf nach prepare: sofort übernehmen, keine Rampe aus den Defaults.
        haveParams_ = true;
        start_ = cur_ = target_;
        rampPos_ = kRampSamples;
        filter_.setParams(cur_.cutoff, cur_.resonance, cur_.type);
        return;
    }
    start_ = cur_; // aus dem aktuellen Wert heraus, damit kein Sprung entsteht
    rampPos_ = 0;
}

void FilterBlock::advanceRamp()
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
        cur_.cutoff = start_.cutoff + (target_.cutoff - start_.cutoff) * t;
        cur_.resonance = start_.resonance + (target_.resonance - start_.resonance) * t;
        cur_.type = start_.type + (target_.type - start_.type) * t;
        cur_.drive = start_.drive + (target_.drive - start_.drive) * t;
        cur_.mix = start_.mix + (target_.mix - start_.mix) * t;
    }
    filter_.setParams(cur_.cutoff, cur_.resonance, cur_.type);
}

void FilterBlock::process(float* l, float* r, int n)
{
    for (int i = 0; i < n; ++i)
    {
        advanceRamp();

        const float dryL = l[i];
        const float dryR = r[i];
        float inL = dryL;
        float inR = dryR;
        const float d = cur_.drive;
        if (d > 0.0f)
        {
            // Weiches Tanh-Drive vor dem Filter; bei d -> 0 stetig identisch (Blend).
            const float g = 1.0f + 9.0f * d;
            const float comp = 1.0f / std::sqrt(g);
            inL = dryL + d * (std::tanh(g * dryL) * comp - dryL);
            inR = dryR + d * (std::tanh(g * dryR) * comp - dryR);
        }
        const float wetL = filter_.process(inL, 0);
        const float wetR = filter_.process(inR, 1);

        const float m = cur_.mix;
        if (m >= 1.0f)
        {
            l[i] = wetL;
            r[i] = wetR;
        }
        else if (m > 0.0f)
        {
            l[i] = dryL + m * (wetL - dryL);
            r[i] = dryR + m * (wetR - dryR);
        }
        // m == 0: Eingang bleibt unverändert (bit-identisch)
    }
}

} // namespace dd
