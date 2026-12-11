#include "engine/fx/FxChain.h"
#include <algorithm>
#include <cmath>
#include "engine/Rng.h"

namespace dd {

bool isValidFxOrder(const FxOrder& order)
{
    std::array<bool, 4> seen {};
    for (FxBlock b : order)
    {
        const int i = static_cast<int>(b);
        if (i < 0 || i > 3 || seen[static_cast<std::size_t>(i)])
            return false;
        seen[static_cast<std::size_t>(i)] = true;
    }
    return true;
}

void FxChain::prepare(double sampleRate, std::uint32_t seed)
{
    filter_.prepare(sampleRate);
    texture_.prepare(sampleRate);
    delay_.prepare(sampleRate, Rng::derive(seed, kDelayStream));
    space_.prepare(sampleRate, Rng::derive(seed, kSpaceStream));
    output_.prepare(sampleRate);
    limiter_.prepare(sampleRate);

    order_ = pending_ = defaultFxOrder();
    duckLen_ = std::max(1, static_cast<int>(std::lround(0.04 * sampleRate)));
    duckPos_ = -1;
    bypassStep_ = 1.0f / static_cast<float>(std::max(1, static_cast<int>(std::lround(0.02 * sampleRate))));
    for (std::size_t i = 0; i < 4; ++i)
        activeGain_[i] = bypassed_[i] ? 0.0f : 1.0f;
    nonFinite_ = 0;
}

void FxChain::setOrder(const FxOrder& requested)
{
    const FxOrder o = isValidFxOrder(requested) ? requested : defaultFxOrder();
    if (duckPos_ < 0)
    {
        if (o == order_)
            return;
        pending_ = o;
        duckPos_ = 0;
        return;
    }
    pending_ = o; // läuft schon: nur das Ziel aktualisieren
}

void FxChain::setOrderImmediate(const FxOrder& requested)
{
    order_ = pending_ = isValidFxOrder(requested) ? requested : defaultFxOrder();
    duckPos_ = -1;
}

void FxChain::setBypass(FxBlock block, bool bypassed)
{
    bypassed_[static_cast<std::size_t>(block)] = bypassed;
}

void FxChain::resetBlock(FxBlock block)
{
    switch (block)
    {
    case FxBlock::Filter: filter_.reset(); break;
    case FxBlock::Texture: texture_.reset(); break;
    case FxBlock::Delay: delay_.reset(); break;
    case FxBlock::Space: space_.reset(); break;
    }
}

void FxChain::runBlock(FxBlock block, float* l, float* r, int n)
{
    switch (block)
    {
    case FxBlock::Filter: filter_.process(l, r, n); break;
    case FxBlock::Texture: texture_.process(l, r, n); break;
    case FxBlock::Delay: delay_.process(l, r, n); break;
    case FxBlock::Space: space_.process(l, r, n); break;
    }
}

// n <= kChunk. Der Block läuft immer; der Bypass-Gain mischt Eingang (dry) und Blockausgang (wet).
void FxChain::runStage(FxBlock block, float* l, float* r, int n)
{
    std::copy(l, l + n, dryL_.begin());
    std::copy(r, r + n, dryR_.begin());

    runBlock(block, l, r, n);

    bool finite = true;
    for (int i = 0; i < n; ++i)
        finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
    if (!finite)
    {
        // Block vergiftet: zurücksetzen, Eingang durchreichen, zählen.
        resetBlock(block);
        std::copy(dryL_.begin(), dryL_.begin() + n, l);
        std::copy(dryR_.begin(), dryR_.begin() + n, r);
        ++nonFinite_;
    }

    const std::size_t bi = static_cast<std::size_t>(block);
    const float target = bypassed_[bi] ? 0.0f : 1.0f;
    float g = activeGain_[bi];
    for (int i = 0; i < n; ++i)
    {
        if (g < target)
            g = std::min(g + bypassStep_, target);
        else if (g > target)
            g = std::max(g - bypassStep_, target);

        if (g >= 1.0f)
            continue; // aktiv: Blockausgang unverändert
        const std::size_t k = static_cast<std::size_t>(i);
        if (g <= 0.0f)
        {
            l[i] = dryL_[k];
            r[i] = dryR_[k];
        }
        else
        {
            l[i] = dryL_[k] + g * (l[i] - dryL_[k]);
            r[i] = dryR_[k] + g * (r[i] - dryR_[k]);
        }
    }
    activeGain_[bi] = g;
}

// Ein Segment mit fester Reihenfolge.
void FxChain::processSegment(float* l, float* r, int n)
{
    for (int pos = 0; pos < n; pos += kChunk)
    {
        const int m = std::min(kChunk, n - pos);
        for (FxBlock b : order_)
            runStage(b, l + pos, r + pos, m);
    }
}

void FxChain::process(float* l, float* r, int n)
{
    // Eingang säubern: NaN/inf würden sonst Delay/Texture-Zustand dauerhaft vergiften.
    for (int i = 0; i < n; ++i)
    {
        if (!std::isfinite(l[i]))
            l[i] = 0.0f;
        if (!std::isfinite(r[i]))
            r[i] = 0.0f;
    }

    int done = 0;
    while (done < n)
    {
        int seg = n - done;
        if (duckPos_ >= 0)
        {
            // Bis zum Tausch (Index duckLen_) bzw. bis zum Ende des Ducks (Index 2*duckLen_ inklusive).
            seg = std::min(seg, duckPos_ < duckLen_ ? duckLen_ - duckPos_ : 2 * duckLen_ + 1 - duckPos_);
        }
        float* sl = l + done;
        float* sr = r + done;
        processSegment(sl, sr, seg);

        if (duckPos_ >= 0)
        {
            for (int i = 0; i < seg; ++i)
            {
                const int k = duckPos_ + i;
                const int steps = k <= duckLen_ ? k : 2 * duckLen_ - k; // g = 1 - steps/duckLen
                const float g = 1.0f - static_cast<float>(steps) / static_cast<float>(duckLen_);
                sl[i] *= g;
                sr[i] *= g;
            }
            duckPos_ += seg;
            if (duckPos_ == duckLen_)
                order_ = pending_; // Tausch bei Gain 0, ab diesem Sample gilt die neue Reihenfolge
            else if (duckPos_ > 2 * duckLen_)
                duckPos_ = (pending_ != order_) ? 0 : -1; // ggf. direkt das nächste Duck
        }
        done += seg;
    }

    output_.process(l, r, n);
    for (int i = 0; i < n; ++i)
        limiter_.process(l[i], r[i]);
}

} // namespace dd
