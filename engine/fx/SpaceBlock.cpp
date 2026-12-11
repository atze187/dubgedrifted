#include "engine/fx/SpaceBlock.h"
#include <algorithm>
#include "engine/Rng.h"

namespace dd {

namespace {
constexpr std::uint32_t kShimmerSeedStream = 0x53504342u; // "SPCB": eigener Seed für den Shimmer-Zweig
} // namespace

void SpaceBlock::prepare(double sampleRate, std::uint32_t seed)
{
    // Der Reverb bekommt den Seed direkt, damit SpaceBlock-Reverb und ein einzelner FdnReverb mit
    // gleichem Seed identisch klingen.
    reverb_.prepare(sampleRate, seed);
    shimmer_.prepare(sampleRate, Rng::derive(seed, kShimmerSeedStream));
}

void SpaceBlock::reset()
{
    reverb_.reset();
    shimmer_.reset();
}

void SpaceBlock::setReverb(float size, float decay, float damping, float mix)
{
    reverb_.setParams(size, decay, damping, mix);
}

void SpaceBlock::setShimmer(float amount, float mix, float feedback, float semitones, float diffusion, float toneHz)
{
    shimmer_.setParams(amount, mix, feedback, semitones, diffusion, toneHz);
}

void SpaceBlock::setFreeze(bool on)
{
    reverb_.setFreeze(on);
    shimmer_.setFreeze(on);
}

void SpaceBlock::process(float* l, float* r, int n)
{
    int pos = 0;
    while (pos < n)
    {
        const int m = std::min(kChunk, n - pos);
        float* bl = l + pos;
        float* br = r + pos;
        std::copy(bl, bl + m, revL_.begin());
        std::copy(br, br + m, revR_.begin());
        std::copy(bl, bl + m, shL_.begin());
        std::copy(br, br + m, shR_.begin());
        reverb_.process(revL_.data(), revR_.data(), m);
        shimmer_.process(shL_.data(), shR_.data(), m);
        for (int i = 0; i < m; ++i)
        {
            const auto k = static_cast<std::size_t>(i);
            // Nur echte Beiträge addieren: ein Wet von exakt 0 (mix 0) lässt den Eingang
            // bit-identisch, auch eine -0 im Eingang.
            if (revL_[k] != 0.0f)
                bl[i] += revL_[k];
            if (revR_[k] != 0.0f)
                br[i] += revR_[k];
            if (shL_[k] != 0.0f)
                bl[i] += shL_[k];
            if (shR_[k] != 0.0f)
                br[i] += shR_[k];
        }
        pos += m;
    }
}

} // namespace dd
