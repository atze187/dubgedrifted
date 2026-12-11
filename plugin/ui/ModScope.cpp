#include "plugin/ui/ModScope.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

ModScope::ModScope()
{
    setInterceptsMouseClicks(false, false);
}

void ModScope::push(float value)
{
    const float v = std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : last_;
    last_ = v;
    ring_[static_cast<std::size_t>(head_)] = v;
    head_ = (head_ + 1) % capacity();
    count_ = std::min(count_ + 1, capacity());
    repaint();
}

std::vector<float> ModScope::snapshot() const
{
    std::vector<float> out;
    out.reserve(static_cast<std::size_t>(count_));
    const int start = (head_ - count_ + capacity()) % capacity();
    for (int i = 0; i < count_; ++i)
        out.push_back(ring_[static_cast<std::size_t>((start + i) % capacity())]);
    return out;
}

void ModScope::setPeriodSeconds(double seconds)
{
    period_ = std::isfinite(seconds) && seconds > 0.0 ? seconds : 0.0;
    repaint();
}

void ModScope::setPhase(float phase)
{
    phase_ = std::isfinite(phase) ? phase - std::floor(phase) : 0.0f;
}

void ModScope::advance(double seconds)
{
    if (period_ > 0.0 && std::isfinite(seconds))
        setPhase(phase_ + static_cast<float>(seconds / period_));
}

float ModScope::yFor(float value) const
{
    const float h = static_cast<float>(getHeight());
    const float pad = std::min(3.0f, h * 0.25f);
    return pad + (1.0f - (value + 1.0f) * 0.5f) * std::max(0.0f, h - 2.0f * pad);
}

juce::Point<float> ModScope::dotPosition() const
{
    const float v = curve_ ? curve_(phase_) : last_;
    return {phase_ * static_cast<float>(getWidth()), yFor(std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : 0.0f)};
}

void ModScope::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds();
    if (b.isEmpty())
        return;
    g.setColour(panel::kLcd);
    g.fillRect(b);
    g.setColour(panel::kEdge);
    g.drawRect(b, 1);
    const float w = static_cast<float>(getWidth());
    g.drawHorizontalLine(juce::roundToInt(yFor(0.0f)), 1.0f, w - 1.0f);

    if (usesPositionDot())
    {
        if (curve_)
        {
            juce::Path p;
            const int n = std::max(2, getWidth() / 2);
            for (int i = 0; i <= n; ++i)
            {
                const float ph = static_cast<float>(i) / static_cast<float>(n);
                const float v = curve_(ph);
                const float y = yFor(std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : 0.0f);
                i == 0 ? p.startNewSubPath(ph * w, y) : p.lineTo(ph * w, y);
            }
            g.setColour(panel::kDim);
            g.strokePath(p, juce::PathStrokeType(1.0f));
        }
        const auto d = dotPosition();
        g.setColour(panel::kAmber);
        g.fillEllipse(d.x - 3.0f, d.y - 3.0f, 6.0f, 6.0f);
        return;
    }

    if (count_ < 2)
        return;
    const auto data = snapshot();
    const float step = w / static_cast<float>(capacity() - 1);
    const float x0 = w - step * static_cast<float>(data.size() - 1);
    juce::Path p;
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        const float x = x0 + step * static_cast<float>(i);
        i == 0 ? p.startNewSubPath(x, yFor(data[i])) : p.lineTo(x, yFor(data[i]));
    }
    g.setColour(panel::kAmber);
    g.strokePath(p, juce::PathStrokeType(1.2f));
}

} // namespace dd::ui
