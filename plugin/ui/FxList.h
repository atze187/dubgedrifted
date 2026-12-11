#pragma once
#include <array>
#include <functional>
#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/fx/FxChain.h"

namespace dd::ui {

// Display name of an effect block (FILTER, TEXTURE, DELAY, SPACE).
const char* fxBlockName(FxBlock b);

// The effect chain as a list: one row per block (Filter, Texture, Delay, Space = reverb + shimmer) in
// chain order. A row has a grip, a marker in the block's colour, the name and a bypass switch.
// A click on a row selects it (the selection is optional: nothing selected is a valid state);
// dragging a row (by the grip at once, by the body after a few pixels) shows it lifted with an
// insertion line and changes the order only on the drop: onOrderChanged fires once per completed
// drag that moved a row, never during it (each committed order change costs a short effect mute in
// the engine). The order handed to the callback is always a permutation of the four blocks.
// The bypass switch fires onBypass at once.
//
// Mouse input goes through pressAt / dragTo / release (local pixels), which the tests call directly.
class FxList final : public juce::Component, public juce::SettableTooltipClient
{
public:
    FxList();

    // order: shown as is (invalid -> default); ignored while a drag runs.
    void setContext(const FxOrder& order, std::optional<FxBlock> selected, const std::array<bool, 4>& bypass);

    std::function<void(FxBlock)> onSelected;
    std::function<void(FxBlock, bool bypassed)> onBypass;
    std::function<void(const FxOrder&)> onOrderChanged;

    const FxOrder& order() const { return order_; }
    FxBlock blockAt(int position) const;
    int positionOf(FxBlock b) const;
    std::optional<FxBlock> selected() const { return selected_; }
    void select(std::optional<FxBlock> b); // no callback
    bool isBypassed(FxBlock b) const { return bypass_[static_cast<std::size_t>(b)]; }

    // Layout seams (local pixels).
    juce::Rectangle<int> rowBounds(int position) const;
    juce::Rectangle<int> bypassBounds(FxBlock b) const;
    juce::Rectangle<int> handleBounds(int position) const;

    // Completes a drag: the row at fromPosition ends up at toPosition (both 0..3). Publishes the new
    // full permutation once if it changed.
    void dragRow(int fromPosition, int toPosition);

    // Mouse seams.
    void pressAt(juce::Point<float> p);
    void dragTo(juce::Point<float> p);
    void release();
    bool isDragging() const { return dragFrom_ >= 0 && dragActive_; }
    // Gap the dragged row would drop into: 0 = before the first row ... 4 = after the last; -1 when no drag runs.
    int insertionSlot() const { return isDragging() ? slot_ : -1; }

    juce::String getTooltip() override;
    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    int rowHeight() const;
    int positionAt(float y) const; // -1 outside the rows
    int slotFor(float y) const;
    void paintRow(juce::Graphics& g, int position, juce::Rectangle<int> r, bool lifted) const;

    FxOrder order_ = defaultFxOrder();
    std::optional<FxBlock> selected_;
    std::array<bool, 4> bypass_{};

    int dragFrom_ = -1;       // row pressed for a possible drag
    bool dragActive_ = false; // the press became a drag
    float pressY_ = 0.0f, grabOffset_ = 0.0f, cursorY_ = 0.0f;
    int slot_ = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxList)
};

} // namespace dd::ui
