#include "engine/fx/OutputStage.h"
#include <algorithm>
#include <cmath>
#include "engine/DspMath.h"

namespace dd {

namespace {
float sanitize(float v, float previous, float lo, float hi)
{
    if (!std::isfinite(v))
        return previous;
    return std::clamp(v, lo, hi);
}
constexpr float kHalfPi = 1.57079632679489661923f;
} // namespace

void OutputStage::prepare(double)
{
    target_ = { 0.0f, 1.0f, 0.0f };
    start_ = cur_ = target_;
    rampPos_ = kRampSamples;
    haveParams_ = false;
    updateGains();
}

void OutputStage::setParams(float pan, float width, float volumeDb)
{
    target_ = {
        sanitize(pan, target_.pan, -1.0f, 1.0f),
        sanitize(width, target_.width, 0.0f, 2.0f),
        sanitize(volumeDb, target_.volumeDb, kMinVolumeDb, 12.0f),
    };
    if (!haveParams_)
    {
        haveParams_ = true;
        start_ = cur_ = target_;
        rampPos_ = kRampSamples;
        updateGains();
        return;
    }
    start_ = cur_;
    rampPos_ = 0;
}

void OutputStage::updateGains()
{
    // Balance: die lautere Seite bleibt bei 1, die andere sinkt mit cos (Equal-Power); pan 0 -> exakt 1.
    float panL = 1.0f, panR = 1.0f;
    if (cur_.pan > 0.0f)
        panL = std::cos(cur_.pan * kHalfPi);
    else if (cur_.pan < 0.0f)
        panR = std::cos(-cur_.pan * kHalfPi);
    const float vol = cur_.volumeDb == 0.0f ? 1.0f : volumeDbToGain(cur_.volumeDb);
    gainL_ = panL * vol;
    gainR_ = panR * vol;
}

void OutputStage::advanceRamp()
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
        cur_.pan = start_.pan + (target_.pan - start_.pan) * t;
        cur_.width = start_.width + (target_.width - start_.width) * t;
        cur_.volumeDb = start_.volumeDb + (target_.volumeDb - start_.volumeDb) * t;
    }
    updateGains();
}

void OutputStage::process(float* l, float* r, int n)
{
    for (int i = 0; i < n; ++i)
    {
        advanceRamp();
        float a = l[i];
        float b = r[i];
        if (cur_.width != 1.0f)
        {
            const float mid = (a + b) * 0.5f;
            const float side = (a - b) * 0.5f * cur_.width;
            a = mid + side;
            b = mid - side;
        }
        if (gainL_ != 1.0f)
            a *= gainL_;
        if (gainR_ != 1.0f)
            b *= gainR_;
        l[i] = a;
        r[i] = b;
    }
}

} // namespace dd
