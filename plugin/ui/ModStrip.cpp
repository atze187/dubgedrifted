#include "plugin/ui/ModStrip.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/PanelLook.h"
#include "plugin/ui/SourceScope.h"

namespace dd::ui {

namespace {
constexpr int kMaxTileW = 150;
constexpr int kGap = 4;
constexpr int kCaptionH = 14;
constexpr int kValueW = 44;
} // namespace

ModStrip::ModStrip(juce::AudioProcessorValueTreeState& apvts) : apvts_(apvts)
{
    for (auto& s : scopes_)
        addChildComponent(s);
}

juce::String ModStrip::tileName(int i)
{
    if (i < 4)
        return "LFO " + juce::String(i + 1);
    if (i < 8)
        return "DRIFT " + juce::String(i - 3);
    if (i < 10)
        return "RANDOM " + juce::String(i - 7);
    return "ENV";
}

int ModStrip::activeCount() const { return static_cast<int>(std::count(active_.begin(), active_.end(), true)); }

juce::String ModStrip::valueText(int i) const
{
    if (!tileShown(i))
        return {};
    const float v = value_[static_cast<std::size_t>(i)];
    return (v >= 0.0f ? "+" : "") + juce::String(v, 2);
}

void ModStrip::feed(const Engine::Meter& meter, const std::array<bool, kNumTiles>& active, double dt)
{
    const bool changed = active != active_;
    active_ = active;
    for (int i = 0; i < kNumTiles; ++i)
    {
        const auto k = static_cast<std::size_t>(i);
        if (!active_[k])
            continue;
        const float v = meterSourceValue(meter, i);
        value_[k] = std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : value_[k];
        feedSourceScope(scopes_[k], i, meter, apvts_, dt);
    }
    if (changed)
        layoutTiles();
    repaint();
}

void ModStrip::layoutTiles()
{
    const int n = activeCount();
    int slot = 0;
    const int maxW = std::max(kMaxTileW, getHeight() * 5 / 4); // tiles grow with a taller strip
    const int w = n > 0 ? std::min(maxW, (getWidth() - (n - 1) * kGap) / n) : 0;
    for (int i = 0; i < kNumTiles; ++i)
    {
        const auto k = static_cast<std::size_t>(i);
        scopes_[k].setVisible(active_[k]);
        if (!active_[k])
            continue;
        tiles_[k] = {slot * (w + kGap), 0, w, getHeight()};
        scopes_[k].setBounds(tiles_[k].withTrimmedTop(kCaptionH).reduced(2));
        ++slot;
    }
}

void ModStrip::resized() { layoutTiles(); }

void ModStrip::paint(juce::Graphics& g)
{
    if (activeCount() == 0)
    {
        g.setColour(panel::kDim);
        g.setFont(panel::mono(10.0f));
        g.drawText("NO ACTIVE MODULATION SOURCES - ROUTE ONE IN THE MATRIX", getLocalBounds(), juce::Justification::centred);
        return;
    }
    for (int i = 0; i < kNumTiles; ++i)
    {
        const auto k = static_cast<std::size_t>(i);
        if (!active_[k])
            continue;
        const auto t = tiles_[k];
        g.setColour(panel::kStrip);
        g.fillRect(t);
        g.setColour(panel::kEdge);
        g.drawRect(t, 1);
        auto head = t.withHeight(kCaptionH).reduced(4, 0);
        g.setFont(panel::mono(9.0f, true));
        g.setColour(panel::kText);
        g.drawText(tileName(i), head, juce::Justification::centredLeft);
        g.setColour(panel::kAmber);
        g.drawText(valueText(i), head.removeFromRight(kValueW), juce::Justification::centredRight);
    }
}

} // namespace dd::ui
