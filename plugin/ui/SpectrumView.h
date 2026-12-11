#pragma once
#include <array>
#include <vector>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/ui/CellGrid.h"

namespace dd::ui {

// Spectrum on the LED cell grid: 90 log-spaced bands (30 Hz .. 18 kHz) of 24 segments each, plus three
// label rows. Colours run blue (low) -> amber -> red (high segments); a single amber cell per band holds
// the peak. UI thread only; analyse() runs one windowed FFT (Hann, kFftSize) over the latest frames and is
// called by the Performance view's timer only while the view shows (analysisCount() counts the calls).
class SpectrumView final : public juce::Component
{
public:
    static constexpr int kBands = 90;
    static constexpr int kSegments = 24;
    static constexpr int kLabelRows = 3;
    static constexpr int kFftOrder = 12;
    static constexpr int kFftSize = 1 << kFftOrder;
    static constexpr double kMinHz = 30.0, kMaxHz = 18000.0;
    static constexpr float kFloorDb = -80.0f; // bottom of the scale; 0 dB (full-scale sine) is the top

    SpectrumView();

    void setSampleRate(double sr);
    // Analyses the latest frames (mono = (l + r) / 2; fewer than kFftSize are right-aligned, zero padded).
    // Non-finite samples count as 0.
    void analyse(const float* l, const float* r, int n);

    // Band levels 0..1: instantaneous, and with falloff (what the cells show).
    const std::array<float, kBands>& instantBands() const { return instant_; }
    const std::array<float, kBands>& bands() const { return smooth_; }
    // Linear amplitude (a full-scale sine gives 1.0) of each FFT bin 0..kFftSize/2 - 1.
    const std::vector<float>& binAmplitudes() const { return bins_; }
    int litSegments(int band) const;
    int peakSegment(int band) const; // 0 = none

    // Lower edge of a band in Hz; band == kBands gives the upper end of the range.
    static double bandLowHz(int band);
    static int bandForHz(double hz);

    static int analysisCount(); // number of analyse() calls so far (test hook)

    const CellGrid& grid() const { return grid_; }
    void setCellScale(float scale);
    void paint(juce::Graphics& g) override;

private:
    CellGrid grid_;
    double sampleRate_ = 48000.0;
    juce::dsp::FFT fft_{kFftOrder};
    std::vector<float> window_, work_, bins_;
    std::array<float, kBands> instant_{}, smooth_{}, peak_{};
    std::array<int, kBands> hold_{};
};

} // namespace dd::ui
