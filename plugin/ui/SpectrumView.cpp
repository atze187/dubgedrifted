#include "plugin/ui/SpectrumView.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
std::atomic<int> gAnalysisCount{0};
constexpr float kFall = 0.045f;      // per analysis (30 Hz): about 1 s from the top to the floor
constexpr float kPeakFall = 0.012f;  // slow fall of the peak mark after the hold
constexpr int kPeakHold = 24;        // analyses (0.8 s)
constexpr int kSegBlueEnd = 12, kSegAmberEnd = 19;

juce::Colour segmentColour(int seg)
{
    if (seg < kSegBlueEnd)
        return panel::kAccent;
    if (seg < kSegAmberEnd)
        return panel::kAmber;
    return panel::kWarn;
}
} // namespace

SpectrumView::SpectrumView()
{
    grid_.cols = kBands;
    grid_.rows = kSegments + kLabelRows;
    window_.resize(kFftSize);
    for (int i = 0; i < kFftSize; ++i) // periodic Hann
        window_[static_cast<std::size_t>(i)] = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i) / static_cast<float>(kFftSize));
    work_.assign(2 * kFftSize, 0.0f);
    bins_.assign(kFftSize / 2, 0.0f);
    setOpaque(true);
    setInterceptsMouseClicks(false, false);
}

int SpectrumView::analysisCount() { return gAnalysisCount.load(std::memory_order_relaxed); }

void SpectrumView::setSampleRate(double sr)
{
    if (std::isfinite(sr) && sr > 1000.0)
        sampleRate_ = sr;
}

double SpectrumView::bandLowHz(int band)
{
    return kMinHz * std::pow(kMaxHz / kMinHz, static_cast<double>(std::clamp(band, 0, kBands)) / kBands);
}

int SpectrumView::bandForHz(double hz)
{
    if (!(hz > kMinHz))
        return 0;
    return std::clamp(static_cast<int>(std::floor(kBands * std::log(hz / kMinHz) / std::log(kMaxHz / kMinHz))), 0, kBands - 1);
}

void SpectrumView::analyse(const float* l, const float* r, int n)
{
    gAnalysisCount.fetch_add(1, std::memory_order_relaxed);
    std::fill(work_.begin(), work_.end(), 0.0f);
    if (l != nullptr && r != nullptr && n > 0)
    {
        const int used = std::min(n, kFftSize);
        const int src = n - used, dst = kFftSize - used;
        for (int i = 0; i < used; ++i)
        {
            const float a = l[src + i], b = r[src + i];
            const float m = 0.5f * ((std::isfinite(a) ? a : 0.0f) + (std::isfinite(b) ? b : 0.0f));
            work_[static_cast<std::size_t>(dst + i)] = m * window_[static_cast<std::size_t>(dst + i)];
        }
    }
    fft_.performFrequencyOnlyForwardTransform(work_.data());

    // Hann coherent gain 0.5: a full-scale sine reads kFftSize / 4.
    const float norm = 4.0f / static_cast<float>(kFftSize);
    for (int k = 0; k < kFftSize / 2; ++k)
        bins_[static_cast<std::size_t>(k)] = work_[static_cast<std::size_t>(k)] * norm;

    const double binHz = sampleRate_ / kFftSize;
    auto level = [](float amp) {
        const float db = 20.0f * std::log10(std::max(amp, 1.0e-9f));
        return std::clamp((db - kFloorDb) / -kFloorDb, 0.0f, 1.0f);
    };
    for (int b = 0; b < kBands; ++b)
    {
        const double lo = bandLowHz(b) / binHz, hi = bandLowHz(b + 1) / binHz;
        const int k0 = static_cast<int>(std::ceil(lo)), k1 = std::min(static_cast<int>(std::floor(hi)), kFftSize / 2 - 1);
        float amp = 0.0f;
        if (k0 <= k1)
            for (int k = k0; k <= k1; ++k)
                amp = std::max(amp, bins_[static_cast<std::size_t>(k)]);
        else // band narrower than a bin: interpolate at its centre
        {
            const double c = 0.5 * (lo + hi);
            const int k = std::clamp(static_cast<int>(std::floor(c)), 0, kFftSize / 2 - 2);
            const float t = static_cast<float>(c - k);
            amp = bins_[static_cast<std::size_t>(k)] * (1.0f - t) + bins_[static_cast<std::size_t>(k + 1)] * t;
        }
        const auto i = static_cast<std::size_t>(b);
        instant_[i] = level(amp);
        smooth_[i] = std::max(instant_[i], smooth_[i] - kFall);
        if (instant_[i] >= peak_[i])
        {
            peak_[i] = instant_[i];
            hold_[i] = kPeakHold;
        }
        else if (hold_[i] > 0)
            --hold_[i];
        else
            peak_[i] = std::max(smooth_[i], peak_[i] - kPeakFall);
    }
    repaint();
}

int SpectrumView::litSegments(int band) const
{
    if (band < 0 || band >= kBands)
        return 0;
    return std::clamp(static_cast<int>(std::floor(smooth_[static_cast<std::size_t>(band)] * kSegments + 0.5f)), 0, kSegments);
}

int SpectrumView::peakSegment(int band) const
{
    if (band < 0 || band >= kBands)
        return 0;
    return std::clamp(static_cast<int>(std::floor(peak_[static_cast<std::size_t>(band)] * kSegments + 0.5f)), 0, kSegments);
}

void SpectrumView::setCellScale(float scale)
{
    if (std::isfinite(scale) && scale > 0.1f && scale != grid_.scale)
    {
        grid_.scale = scale;
        repaint();
    }
}

void SpectrumView::paint(juce::Graphics& g)
{
    g.fillAll(panel::kLcd);
    const auto off = panel::kStrip.brighter(0.06f);
    for (int b = 0; b < kBands; ++b)
    {
        const int lit = litSegments(b), peak = peakSegment(b);
        for (int s = 0; s < kSegments; ++s)
        {
            const int row = kSegments - 1 - s;
            if (s == peak - 1 && peak > lit)
                grid_.paintCell(g, b, row, panel::kAmber);
            else if (s < lit)
                grid_.paintCell(g, b, row, segmentColour(s));
            else
                grid_.paintCell(g, b, row, off);
        }
    }

    // Label rows: frequency marks under the matching band
    g.setColour(panel::kDim);
    g.setFont(panel::mono(std::max(8.0f, 9.0f * grid_.scale)));
    const auto labelTop = grid_.cellRect(0, kSegments).getY();
    const int labelH = grid_.height() - labelTop;
    for (const double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 16000.0})
    {
        const auto c = grid_.cellRect(bandForHz(hz), 0);
        const juce::String t = hz >= 1000.0 ? juce::String(juce::roundToInt(hz / 1000.0)) + "K" : juce::String(juce::roundToInt(hz));
        g.drawText(t, c.getX() - 14, labelTop, 28 + c.getWidth(), labelH, juce::Justification::centred);
    }
}

} // namespace dd::ui
