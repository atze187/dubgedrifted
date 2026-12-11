#include "plugin/ui/CpuMeter.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
constexpr float kWarnPercent = 50.0f;
constexpr float kDangerPercent = 80.0f;
constexpr int kRefreshHz = 10;
} // namespace

CpuMeter::CpuMeter()
{
    panel::styleLcd(*this, panel::kDim);
    setLoadPercent(0.0f);
}

CpuMeter::~CpuMeter() { stopTimer(); }

void CpuMeter::setSource(std::function<float()> source)
{
    source_ = std::move(source);
    if (source_)
    {
        refresh();
        startTimerHz(kRefreshHz);
    }
    else
        stopTimer();
}

void CpuMeter::refresh()
{
    if (source_)
        setLoadPercent(source_());
}

void CpuMeter::setLoadPercent(float percent)
{
    percent_ = std::isfinite(percent) ? std::clamp(percent, 0.0f, 100.0f) : 0.0f;
    setText("CPU " + juce::String(juce::roundToInt(percent_)) + " %", juce::dontSendNotification);
    const auto colour = percent_ >= kDangerPercent ? panel::kWarn
                      : percent_ >= kWarnPercent   ? panel::kAmber
                                                   : panel::kDim;
    setColour(juce::Label::textColourId, colour);
}

void CpuMeter::timerCallback() { refresh(); }

} // namespace dd::ui
