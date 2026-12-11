#pragma once
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/ui/CellGrid.h"

namespace dd::ui {

// Vector scope (goniometer) on a 36 x 36 LED cell grid. L/R are rotated onto the M/S axes (mono = a
// vertical line, hard left or right = diagonals); every sample adds energy to its cell, and the energy
// fades exponentially (phosphor) at kFadeSeconds, also after the samples stop. Faint axis cells mark the
// M and S axes. Readouts below the grid: correlation (-1..+1) and the L/R peak levels in dB.
// Non-finite samples are skipped. UI thread only.
class VectorScope final : public juce::Component
{
public:
    static constexpr int kCells = 36;
    static constexpr double kFadeSeconds = 0.3;

    VectorScope();

    // Fades by dt, then adds the frames. l/r may be null with n = 0 (only the fade runs).
    void update(const float* l, const float* r, int n, double dt);

    float cellEnergy(int cx, int cy) const; // 0..1
    float correlation() const { return correlation_; }
    // Peak level since the last updates in dB (floor -90).
    float levelDb(int channel) const;

    const CellGrid& grid() const { return grid_; }
    void setCellScale(float scale);
    // Height below the grid used by the readouts (pixels at the current scale).
    int readoutHeight() const;
    void paint(juce::Graphics& g) override;

private:
    CellGrid grid_;
    std::array<float, kCells * kCells> energy_{};
    double sumLr_ = 0.0, sumLl_ = 0.0, sumRr_ = 0.0;
    float correlation_ = 0.0f;
    std::array<float, 2> peak_{};
};

} // namespace dd::ui
