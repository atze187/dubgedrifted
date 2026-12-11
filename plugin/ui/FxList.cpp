#include "plugin/ui/FxList.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
using namespace panel;

constexpr int kBlocks = 4;
constexpr int kRowGap = 2;
constexpr int kHandleW = 14;
constexpr int kMarkerW = 4;
constexpr int kSwitchW = 34;
constexpr int kSwitchH = 14;
constexpr int kSwitchInset = 4;
constexpr float kDragThreshold = 4.0f; // a body press becomes a drag after this many pixels

juce::Colour blockColour(FxBlock b)
{
    switch (b)
    {
        case FxBlock::Filter: return juce::Colour(0xff5aa9e6);
        case FxBlock::Texture: return juce::Colour(0xffe0816a);
        case FxBlock::Delay: return juce::Colour(0xffffb347);
        case FxBlock::Space: return juce::Colour(0xff7fe3a0);
    }
    return kDim;
}

FxOrder sanitized(const FxOrder& o) { return isValidFxOrder(o) ? o : defaultFxOrder(); }
} // namespace

const char* fxBlockName(FxBlock b)
{
    switch (b)
    {
        case FxBlock::Filter: return "FILTER";
        case FxBlock::Texture: return "TEXTURE";
        case FxBlock::Delay: return "DELAY";
        case FxBlock::Space: return "SPACE";
    }
    return "";
}

FxList::FxList() { setInterceptsMouseClicks(true, false); }

void FxList::setContext(const FxOrder& order, std::optional<FxBlock> selected, const std::array<bool, 4>& bypass)
{
    if (!isDragging())
        order_ = sanitized(order);
    selected_ = selected;
    bypass_ = bypass;
    repaint();
}

void FxList::select(std::optional<FxBlock> b)
{
    if (b == selected_)
        return;
    selected_ = b;
    repaint();
}

FxBlock FxList::blockAt(int position) const
{
    return order_[static_cast<std::size_t>(std::clamp(position, 0, kBlocks - 1))];
}

int FxList::positionOf(FxBlock b) const
{
    for (int k = 0; k < kBlocks; ++k)
        if (order_[static_cast<std::size_t>(k)] == b)
            return k;
    return 0;
}

int FxList::rowHeight() const { return std::clamp(getHeight() / kBlocks, 18, 28); }

juce::Rectangle<int> FxList::rowBounds(int position) const
{
    if (position < 0 || position >= kBlocks)
        return {};
    const int h = rowHeight();
    return {0, position * h, getWidth(), h - kRowGap};
}

juce::Rectangle<int> FxList::handleBounds(int position) const
{
    const auto row = rowBounds(position);
    return row.isEmpty() ? row : row.withWidth(kHandleW);
}

juce::Rectangle<int> FxList::bypassBounds(FxBlock b) const
{
    const auto row = rowBounds(positionOf(b));
    return {row.getRight() - kSwitchInset - kSwitchW, row.getCentreY() - kSwitchH / 2, kSwitchW, kSwitchH};
}

int FxList::positionAt(float y) const
{
    if (y < 0.0f)
        return -1;
    const int k = static_cast<int>(std::floor(y / static_cast<float>(rowHeight())));
    return k >= 0 && k < kBlocks ? k : -1;
}

int FxList::slotFor(float y) const
{
    const float s = y / static_cast<float>(rowHeight());
    return std::clamp(static_cast<int>(std::lround(s)), 0, kBlocks);
}

void FxList::dragRow(int fromPosition, int toPosition)
{
    if (fromPosition < 0 || fromPosition >= kBlocks || toPosition < 0 || toPosition >= kBlocks
        || fromPosition == toPosition)
        return;
    auto o = order_;
    if (fromPosition < toPosition)
        std::rotate(o.begin() + fromPosition, o.begin() + fromPosition + 1, o.begin() + toPosition + 1);
    else
        std::rotate(o.begin() + toPosition, o.begin() + fromPosition, o.begin() + fromPosition + 1);
    jassert(isValidFxOrder(o));
    order_ = o;
    repaint();
    if (onOrderChanged)
        onOrderChanged(order_);
}

void FxList::pressAt(juce::Point<float> p)
{
    dragFrom_ = -1;
    dragActive_ = false;
    const int k = positionAt(p.y);
    if (k < 0 || p.x < 0.0f || p.x >= static_cast<float>(getWidth()))
        return;
    const auto b = blockAt(k);
    if (bypassBounds(b).toFloat().contains(p))
    {
        bypass_[static_cast<std::size_t>(b)] = !bypass_[static_cast<std::size_t>(b)];
        repaint();
        if (onBypass)
            onBypass(b, isBypassed(b));
        return;
    }
    dragFrom_ = k;
    pressY_ = p.y;
    cursorY_ = p.y;
    grabOffset_ = p.y - static_cast<float>(rowBounds(k).getY());
    slot_ = slotFor(p.y);
    if (handleBounds(k).toFloat().contains(p))
    {
        dragActive_ = true; // the grip drags at once and does not select
        repaint();
        return;
    }
    if (selected_ != b)
    {
        selected_ = b;
        repaint();
        if (onSelected)
            onSelected(b);
    }
}

void FxList::dragTo(juce::Point<float> p)
{
    if (dragFrom_ < 0)
        return;
    if (!dragActive_ && std::abs(p.y - pressY_) < kDragThreshold)
        return;
    dragActive_ = true;
    cursorY_ = p.y;
    slot_ = slotFor(p.y);
    repaint();
}

void FxList::release()
{
    const bool wasDrag = isDragging();
    const int from = dragFrom_;
    const int slot = slot_;
    dragFrom_ = -1;
    dragActive_ = false;
    slot_ = -1;
    if (!wasDrag)
        return;
    repaint();
    dragRow(from, slot > from ? slot - 1 : slot); // the one publish of the drag
}

juce::String FxList::getTooltip()
{
    const auto m = getMouseXYRelative().toFloat();
    const int k = positionAt(m.y);
    if (k < 0)
        return {};
    const auto b = blockAt(k);
    const juce::String name = fxBlockName(b);
    if (bypassBounds(b).toFloat().contains(m))
        return name + (isBypassed(b) ? " is bypassed (click to switch on)" : " is on (click to bypass)");
    if (handleBounds(k).toFloat().contains(m))
        return "Drag to move " + name + " in the effect chain";
    return "Show the " + name + " settings (drag to reorder)";
}

void FxList::mouseMove(const juce::MouseEvent& e)
{
    const int k = positionAt(e.position.y);
    if (k >= 0 && handleBounds(k).toFloat().contains(e.position))
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    else if (k >= 0 && bypassBounds(blockAt(k)).toFloat().contains(e.position))
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void FxList::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    pressAt(e.position);
}

void FxList::mouseDrag(const juce::MouseEvent& e) { dragTo(e.position); }

void FxList::mouseUp(const juce::MouseEvent&) { release(); }

void FxList::paintRow(juce::Graphics& g, int position, juce::Rectangle<int> r, bool lifted) const
{
    const auto b = blockAt(position);
    const bool sel = selected_ == b;
    const bool off = isBypassed(b);
    g.setColour(lifted ? kButton.brighter(0.08f) : sel ? kButton : kStrip);
    g.fillRect(r);
    g.setColour(lifted ? kAccent : sel ? kEdgeLight : kEdge);
    g.drawRect(r, 1);

    const auto h = r.withWidth(kHandleW).toFloat();
    g.setColour(lifted ? kText : kDim);
    for (int l = -1; l <= 1; ++l)
        g.fillRect(juce::Rectangle<float>(h.getCentreX() - 3.0f, h.getCentreY() + static_cast<float>(l) * 3.0f - 0.5f,
                                          6.0f, 1.0f));

    auto rest = r.withTrimmedLeft(kHandleW);
    g.setColour(off ? blockColour(b).withAlpha(0.3f) : blockColour(b));
    g.fillRect(rest.removeFromLeft(kMarkerW).reduced(0, 4));
    rest.removeFromLeft(5);

    const auto sw = bypassBounds(b).withY(r.getCentreY() - kSwitchH / 2);
    rest.setRight(sw.getX() - 2);
    g.setFont(mono(10.0f, sel || lifted));
    g.setColour(off ? kDim : sel || lifted ? kText : kDim.brighter(0.3f));
    g.drawFittedText(fxBlockName(b), rest, juce::Justification::centredLeft, 1, 0.8f);

    // Switch: filled in the block colour when on, outlined when bypassed.
    const auto s = sw.toFloat();
    if (!off)
    {
        g.setColour(blockColour(b));
        g.fillRect(s);
        g.setColour(kLcd);
    }
    else
    {
        g.setColour(kLcd);
        g.fillRect(s);
        g.setColour(kEdgeLight);
        g.drawRect(s, 1.0f);
        g.setColour(kDim);
    }
    g.setFont(mono(9.0f, true));
    g.drawText(off ? "BYP" : "ON", sw, juce::Justification::centred, false);
}

void FxList::paint(juce::Graphics& g)
{
    int dragged = -1;
    if (isDragging())
        dragged = dragFrom_;
    for (int k = 0; k < kBlocks; ++k)
    {
        if (k == dragged)
        {
            const auto r = rowBounds(k);
            g.setColour(kLcd);
            g.fillRect(r);
            g.setColour(kEdge);
            g.drawRect(r, 1);
            continue;
        }
        paintRow(g, k, rowBounds(k), false);
    }
    if (dragged < 0)
        return;

    auto lifted = rowBounds(dragged);
    const int y = juce::roundToInt(cursorY_ - grabOffset_);
    lifted.setY(std::clamp(y, 0, std::max(0, getHeight() - lifted.getHeight())));
    lifted = lifted.reduced(2, 0).translated(2, 0);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRect(lifted.translated(2, 3));
    paintRow(g, dragged, lifted, true);

    const int lineY = std::clamp(slot_ * rowHeight() - kRowGap / 2 - 1, 0, std::max(0, getHeight() - 2));
    g.setColour(kAccent);
    g.fillRect(0, lineY, getWidth(), 2);
    g.fillRect(0, lineY - 2, 2, 6);
    g.fillRect(getWidth() - 2, lineY - 2, 2, 6);
}

} // namespace dd::ui
