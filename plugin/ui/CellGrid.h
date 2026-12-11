#pragma once
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

namespace dd::ui {

// The LED cell grid all three graphs of the Performance view are drawn on (spec 7.1): square cells of
// kCellSize px every kCellPitch px, i.e. a 1 px gap. When the window scales, the whole grid scales by
// `scale`; every graph gets the same scale from the view, so cell pitch and size stay identical.
constexpr int kCellPitch = 5;
constexpr int kCellSize = 4;

// Colour of an unlit cell in all three graphs: slightly lighter than the panel.
inline const juce::Colour kCellOff{0xff1e2228};

struct CellGrid
{
    int cols = 0, rows = 0;
    float scale = 1.0f;

    // Cell (cx, cy) in the local pixels of the graph. Edges are rounded, so the cells stay crisp and the
    // gaps never close at any scale.
    juce::Rectangle<int> cellRect(int cx, int cy) const
    {
        const auto x0 = juce::roundToInt(static_cast<float>(cx * kCellPitch) * scale);
        const auto y0 = juce::roundToInt(static_cast<float>(cy * kCellPitch) * scale);
        const auto w = std::max(1, juce::roundToInt(static_cast<float>(kCellSize) * scale));
        return {x0, y0, w, w};
    }
    // Sets the scale (ignores non-finite or tiny values); true if it changed.
    bool setScale(float s)
    {
        if (!std::isfinite(s) || s <= 0.1f || s == scale)
            return false;
        scale = s;
        return true;
    }
    int width() const { return cols > 0 ? cellRect(cols - 1, 0).getRight() : 0; }
    int height() const { return rows > 0 ? cellRect(0, rows - 1).getBottom() : 0; }
    void paintCell(juce::Graphics& g, int cx, int cy, juce::Colour c) const
    {
        g.setColour(c);
        g.fillRect(cellRect(cx, cy));
    }
};

} // namespace dd::ui
