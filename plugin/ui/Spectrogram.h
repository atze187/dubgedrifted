#pragma once
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/ui/CellGrid.h"

namespace dd::ui {

// Spectrogram on the LED cell grid: 90 columns of time over 60 s (one column per 0.67 s) by 30 rows of
// frequency (three spectrum bands per row, low at the bottom). Colour comes in kSteps steps; the
// right-most column is "now" and is drawn in amber. Fed with the band levels (0..1) of the spectrum:
// update() adds one column whenever kSecondsPerColumn have passed, independent of the UI rate.
class Spectrogram final : public juce::Component
{
public:
    static constexpr int kCols = 90;
    static constexpr int kRows = 30;
    static constexpr int kBandsPerRow = 3;
    static constexpr int kSteps = 6;
    static constexpr double kSeconds = 60.0;
    static constexpr double kSecondsPerColumn = kSeconds / kCols;

    Spectrogram();

    // Adds one column now (the oldest drops off on the left). Levels are clamped to 0..1, non-finite = 0.
    void addColumn(const std::array<float, kCols>& bandLevels);
    // Advances the clock by dt seconds; adds a column when one is due (at most one per call). True if added.
    bool update(double dt, const std::array<float, kCols>& bandLevels);

    int columnsAdded() const { return columns_; }
    // Colour step 0 (off) .. kSteps of a cell; col 0 is the oldest, row 0 the highest frequencies.
    int cellStep(int col, int row) const;

    const CellGrid& grid() const { return grid_; }
    void setCellScale(float scale);
    void paint(juce::Graphics& g) override;

private:
    CellGrid grid_;
    std::array<std::array<std::uint8_t, kRows>, kCols> steps_{};
    double clock_ = 0.0;
    int columns_ = 0;
};

} // namespace dd::ui
