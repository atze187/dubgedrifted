#include "plugin/ui/Spectrogram.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
// Steps 1..6: dark blue -> blue -> light blue -> dim amber -> amber -> red
const juce::Colour kStepColour[Spectrogram::kSteps + 1] = {
    juce::Colour(0xff1b2026), juce::Colour(0xff1c3550), juce::Colour(0xff25598a), juce::Colour(0xff5aa9e6),
    juce::Colour(0xffb08a46), juce::Colour(0xffffb347), juce::Colour(0xffe0816a)};
} // namespace

Spectrogram::Spectrogram()
{
    grid_.cols = kCols;
    grid_.rows = kRows;
    setOpaque(true);
    setInterceptsMouseClicks(false, false);
}

void Spectrogram::addColumn(const std::array<float, kCols>& levels)
{
    std::rotate(steps_.begin(), steps_.begin() + 1, steps_.end()); // oldest to the end, then overwritten
    auto& col = steps_.back();
    for (int row = 0; row < kRows; ++row)
    {
        const int group = kRows - 1 - row; // row 0 = top = highest bands
        float level = 0.0f;
        for (int k = 0; k < kBandsPerRow; ++k)
        {
            const float v = levels[static_cast<std::size_t>(group * kBandsPerRow + k)];
            if (std::isfinite(v))
                level = std::max(level, v);
        }
        col[static_cast<std::size_t>(row)] = static_cast<std::uint8_t>(std::clamp(juce::roundToInt(std::clamp(level, 0.0f, 1.0f) * kSteps), 0, kSteps));
    }
    ++columns_;
    repaint();
}

bool Spectrogram::update(double dt, const std::array<float, kCols>& levels)
{
    if (std::isfinite(dt) && dt > 0.0)
        clock_ += dt;
    if (clock_ < kSecondsPerColumn)
        return false;
    clock_ = std::fmod(clock_, kSecondsPerColumn);
    addColumn(levels);
    return true;
}

int Spectrogram::cellStep(int col, int row) const
{
    if (col < 0 || col >= kCols || row < 0 || row >= kRows)
        return 0;
    return steps_[static_cast<std::size_t>(col)][static_cast<std::size_t>(row)];
}

void Spectrogram::setCellScale(float scale)
{
    if (std::isfinite(scale) && scale > 0.1f && scale != grid_.scale)
    {
        grid_.scale = scale;
        repaint();
    }
}

void Spectrogram::paint(juce::Graphics& g)
{
    g.fillAll(panel::kLcd);
    for (int c = 0; c < kCols; ++c)
        for (int r = 0; r < kRows; ++r)
        {
            const int step = cellStep(c, r);
            juce::Colour colour = kStepColour[step];
            if (c == kCols - 1 && step > 0) // "now": amber, brightness follows the level
                colour = panel::kAmber.withMultipliedBrightness(0.35f + 0.65f * static_cast<float>(step) / kSteps);
            grid_.paintCell(g, c, r, colour);
        }
}

} // namespace dd::ui
