#include "plugin/ui/VectorScope.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
constexpr float kHit = 0.07f; // energy added per sample
constexpr float kSqrtHalf = 0.70710678f;
constexpr float kPeakFall = 0.9f; // per update
float toDb(float lin) { return lin > 1.0e-4f ? std::max(-90.0f, 20.0f * std::log10(lin)) : -90.0f; }
} // namespace

VectorScope::VectorScope()
{
    grid_.cols = kCells;
    grid_.rows = kCells;
    setOpaque(true);
    setInterceptsMouseClicks(false, false);
}

void VectorScope::update(const float* l, const float* r, int n, double dt)
{
    const double fadeDt = std::isfinite(dt) ? std::clamp(dt, 0.0, 1.0) : 0.0;
    const float fade = static_cast<float>(std::exp(-fadeDt / kFadeSeconds));
    for (auto& e : energy_)
        e = e * fade < 1.0e-3f ? 0.0f : e * fade;
    sumLr_ *= fade;
    sumLl_ *= fade;
    sumRr_ *= fade;
    peak_[0] *= kPeakFall;
    peak_[1] *= kPeakFall;

    if (l != nullptr && r != nullptr)
        for (int i = 0; i < n; ++i)
        {
            const float a = l[i], b = r[i];
            if (!std::isfinite(a) || !std::isfinite(b) || (a == 0.0f && b == 0.0f)) // silence leaves no dot
                continue;
            const float x = std::clamp((a - b) * kSqrtHalf, -1.0f, 1.0f); // S
            const float y = std::clamp((a + b) * kSqrtHalf, -1.0f, 1.0f); // M
            const int cx = std::clamp(static_cast<int>(std::floor((x + 1.0f) * 0.5f * kCells)), 0, kCells - 1);
            const int cy = std::clamp(static_cast<int>(std::floor((1.0f - y) * 0.5f * kCells)), 0, kCells - 1);
            auto& e = energy_[static_cast<std::size_t>(cy * kCells + cx)];
            e = std::min(1.0f, e + kHit);
            sumLr_ += static_cast<double>(a) * b;
            sumLl_ += static_cast<double>(a) * a;
            sumRr_ += static_cast<double>(b) * b;
            peak_[0] = std::max(peak_[0], std::min(std::abs(a), 4.0f));
            peak_[1] = std::max(peak_[1], std::min(std::abs(b), 4.0f));
        }
    const double den = std::sqrt(sumLl_ * sumRr_);
    correlation_ = den > 1.0e-9 ? static_cast<float>(std::clamp(sumLr_ / den, -1.0, 1.0)) : 0.0f;
    repaint();
}

float VectorScope::cellEnergy(int cx, int cy) const
{
    if (cx < 0 || cx >= kCells || cy < 0 || cy >= kCells)
        return 0.0f;
    return energy_[static_cast<std::size_t>(cy * kCells + cx)];
}

float VectorScope::levelDb(int channel) const { return toDb(peak_[static_cast<std::size_t>(std::clamp(channel, 0, 1))]); }

void VectorScope::setCellScale(float scale)
{
    if (std::isfinite(scale) && scale > 0.1f && scale != grid_.scale)
    {
        grid_.scale = scale;
        repaint();
    }
}

int VectorScope::readoutHeight() const { return juce::roundToInt(30.0f * grid_.scale); }

void VectorScope::paint(juce::Graphics& g)
{
    g.fillAll(panel::kLcd);
    const auto off = panel::kStrip.brighter(0.06f);
    const auto axis = panel::kEdge;
    constexpr int mid = kCells / 2; // x = 0 / y = 0 fall into this cell
    for (int cy = 0; cy < kCells; ++cy)
        for (int cx = 0; cx < kCells; ++cx)
        {
            const float e = cellEnergy(cx, cy);
            juce::Colour c = (cx == mid || cy == mid) ? axis : off;
            if (e > 0.04f)
            {
                const int step = std::clamp(static_cast<int>(std::ceil(e * 5.0f)), 1, 5); // 5 phosphor steps
                c = panel::kGreen.withMultipliedBrightness(0.2f + 0.8f * static_cast<float>(step) / 5.0f);
            }
            grid_.paintCell(g, cx, cy, c);
        }

    const auto below = juce::Rectangle<int>(0, grid_.height(), getWidth(), getHeight() - grid_.height());
    g.setFont(panel::mono(std::max(8.0f, 10.0f * grid_.scale)));
    g.setColour(panel::kAmber);
    g.drawText("CORR " + juce::String(correlation_, 2), below.withHeight(below.getHeight() / 2), juce::Justification::centredLeft);
    g.setColour(panel::kDim);
    g.drawText("L " + juce::String(levelDb(0), 1) + "  R " + juce::String(levelDb(1), 1) + " dB",
               below.withTrimmedTop(below.getHeight() / 2), juce::Justification::centredLeft);
}

} // namespace dd::ui
