#include "engine/fx/TextureBlock.h"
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

void TextureBlock::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    satL_.prepare(sampleRate);
    satR_.prepare(sampleRate);
    resL_.prepare(sampleRate);
    resR_.prepare(sampleRate);
    crush_.reset();
    target_ = { 0.0f, 1000.0f, 0.0f, 16.0f, 1.0f, 0.0f, 1.0f };
    start_ = cur_ = target_;
    rampPos_ = kRampSamples;
    haveParams_ = false;
}

void TextureBlock::reset()
{
    satL_.reset();
    satR_.reset();
    resL_.reset();
    resR_.reset();
    crush_.reset();
}

void TextureBlock::setParams(float satAmount, float resFreqHz, float resFeedback, float bitDepth,
                             float crushRate, float crushMix, float mix)
{
    const float maxHz = 0.49f * static_cast<float>(sampleRate_);
    target_ = {
        sanitize(satAmount, target_.sat, 0.0f, 1.0f),
        sanitize(resFreqHz, target_.resFreq, Resonator::kMinFreqHz, maxHz),
        sanitize(resFeedback, target_.resFeedback, 0.0f, 0.98f),
        sanitize(bitDepth, target_.bits, 1.0f, 16.0f),
        sanitize(crushRate, target_.rate, 1.0f, 64.0f),
        sanitize(crushMix, target_.crushMix, 0.0f, 1.0f),
        sanitize(mix, target_.mix, 0.0f, 1.0f),
    };
    if (!haveParams_)
    {
        // Erster Aufruf nach prepare: sofort übernehmen, keine Rampe aus den Defaults.
        haveParams_ = true;
        start_ = cur_ = target_;
        rampPos_ = kRampSamples;
        return;
    }
    start_ = cur_; // aus dem aktuellen Wert heraus, damit kein Sprung entsteht
    rampPos_ = 0;
}

void TextureBlock::advanceRamp()
{
    if (rampPos_ >= kRampSamples)
        return;
    ++rampPos_;
    if (rampPos_ >= kRampSamples)
    {
        cur_ = target_; // exakt landen
        return;
    }
    const float t = static_cast<float>(rampPos_) / static_cast<float>(kRampSamples);
    auto lerp = [t](float a, float b) { return a + (b - a) * t; };
    cur_.sat = lerp(start_.sat, target_.sat);
    cur_.resFreq = lerp(start_.resFreq, target_.resFreq);
    cur_.resFeedback = lerp(start_.resFeedback, target_.resFeedback);
    cur_.bits = lerp(start_.bits, target_.bits);
    cur_.rate = lerp(start_.rate, target_.rate);
    cur_.crushMix = lerp(start_.crushMix, target_.crushMix);
    cur_.mix = lerp(start_.mix, target_.mix);
}

void TextureBlock::process(float* l, float* r, int n)
{
    const float sr = static_cast<float>(sampleRate_);
    for (int i = 0; i < n; ++i)
    {
        advanceRamp();

        const float dryL = l[i];
        const float dryR = r[i];

        // 1. Saturation (ADAA, bei 0 bit-genau transparent)
        float wl = satL_.process(dryL, cur_.sat);
        float wr = satR_.process(dryR, cur_.sat);

        // 2. Resonator: Delay = sr / freq (Bruchteil wird interpoliert)
        const float delay = sr / cur_.resFreq;
        wl = resL_.process(wl, delay, cur_.resFeedback);
        wr = resR_.process(wr, delay, cur_.resFeedback);

        // 3. Bitcrush
        crush_.process(wl, wr, cur_.bits, cur_.rate, cur_.crushMix);

        // 4. Block-Mix über alles; mix == 0 lässt den Eingang bit-identisch stehen
        const float m = cur_.mix;
        if (m >= 1.0f)
        {
            l[i] = wl;
            r[i] = wr;
        }
        else if (m > 0.0f)
        {
            l[i] = dryL + m * (wl - dryL);
            r[i] = dryR + m * (wr - dryR);
        }
    }
}

} // namespace dd
