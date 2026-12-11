#include "plugin/ui/MatrixPanel.h"
#include <algorithm>
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

// ---------------------------------------------------------------------------------------------
// MatrixTab

MatrixTab::MatrixTab(bool isGroup) : isGroup_(isGroup)
{
    if (isGroup_)
    {
        switch_.setButtonText("ON");
        switch_.setClickingTogglesState(true);
        switch_.setToggleState(true, juce::dontSendNotification);
        switch_.setTooltip("Group on/off: switches all eight slots of this tab without clearing them");
        switch_.onClick = [this] {
            if (onGroupSwitch)
                onGroupSwitch(switch_.getToggleState());
        };
        addAndMakeVisible(switch_);
        setTooltip("Double click to rename");
    }
}

void MatrixTab::setContent(const juce::String& title, int badge, bool selected, bool groupOn)
{
    if (title != title_ || badge != badge_ || selected != selected_ || (isGroup_ && groupOn != switch_.getToggleState()))
    {
        title_ = title;
        badge_ = badge;
        selected_ = selected;
        if (isGroup_)
            switch_.setToggleState(groupOn, juce::dontSendNotification);
        repaint();
    }
}

juce::Rectangle<int> MatrixTab::titleBounds() const
{
    auto r = getLocalBounds();
    if (isGroup_)
        r.removeFromRight(30);
    return r;
}

void MatrixTab::resized()
{
    if (isGroup_)
        switch_.setBounds(getLocalBounds().removeFromRight(28).reduced(1, 3));
}

void MatrixTab::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(selected_ ? panel::kButton.brighter(0.1f) : panel::kStrip);
    g.fillRoundedRectangle(r, 2.0f);
    g.setColour(selected_ ? panel::kAccent : panel::kEdge);
    g.drawRoundedRectangle(r, 2.0f, 1.0f);

    auto text = titleBounds().reduced(6, 0);
    const bool off = isGroup_ && !switch_.getToggleState();
    g.setColour(selected_ ? panel::kText : panel::kDim);
    g.setOpacity(off ? 0.5f : 1.0f);
    g.setFont(panel::mono(11.0f, selected_));
    auto badgeArea = text.removeFromRight(24);
    g.drawText(title_.toUpperCase(), text, juce::Justification::centredLeft, true);
    g.setColour(badge_ > 0 ? panel::kAmber : panel::kDim);
    g.setFont(panel::mono(10.0f));
    g.drawText(juce::String(badge_), badgeArea, juce::Justification::centredRight, false);
}

void MatrixTab::mouseUp(const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && onSelect)
        onSelect();
}

void MatrixTab::mouseDoubleClick(const juce::MouseEvent&)
{
    if (isGroup_ && onRename)
        onRename();
}

// ---------------------------------------------------------------------------------------------
// MatrixPanel

MatrixPanel::MatrixPanel(DubgedriftedProcessor& processor) : processor_(processor)
{
    for (int g = 0; g < kNumGroups; ++g)
        names_[static_cast<std::size_t>(g)] = defaultGroupName(g);

    for (int t = 0; t < kNumTabs; ++t)
    {
        auto tab = std::make_unique<MatrixTab>(t < kNumGroups);
        tab->onSelect = [this, t] { setTab(t); };
        if (t < kNumGroups)
        {
            tab->onRename = [this, t] { beginRename(t); };
            tab->onGroupSwitch = [this, t](bool on) {
                processor_.setGroupOn(t, on);
                refresh();
            };
        }
        addAndMakeVisible(*tab);
        tabs_[static_cast<std::size_t>(t)] = std::move(tab);
    }

    for (int s = 0; s < kNumSlots; ++s)
    {
        auto r = std::make_unique<SlotRow>(processor_.parameters(), s);
        r->onChanged = [this](int slot, const ModSlot& m) { rowChanged(slot, m); };
        content_.addChildComponent(*r);
        rows_[static_cast<std::size_t>(s)] = std::move(r);
    }
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);

    refresh();
    setTab(0);
}

MatrixPanel::~MatrixPanel()
{
    renameEditor_.reset();
    retiredEditor_.reset();
    viewport_.setViewedComponent(nullptr, false);
}

juce::String MatrixPanel::tabTitle(int tab) const
{
    if (tab >= 0 && tab < kNumGroups)
        return names_[static_cast<std::size_t>(tab)];
    return "ALLE";
}

int MatrixPanel::tabBadge(int tab) const
{
    int n = 0;
    for (int s = 0; s < kNumSlots; ++s)
        if (used_[static_cast<std::size_t>(s)] && (tab == kAllTab || s / kSlotsPerGroup == tab))
            ++n;
    return n;
}

void MatrixPanel::setTab(int tab)
{
    tab_ = juce::jlimit(0, kNumTabs - 1, tab);
    finishRename(false);
    refresh();
}

void MatrixPanel::refresh() { applyState(processor_.getPluginState()); }

void MatrixPanel::applyState(const PluginState& s)
{
    for (int g = 0; g < kNumGroups; ++g)
        names_[static_cast<std::size_t>(g)] = s.groupNames[static_cast<std::size_t>(g)];
    for (int i = 0; i < kNumSlots; ++i)
    {
        const auto si = static_cast<std::size_t>(i);
        rows_[si]->setValue(s.slots[si]);
        rows_[si]->setDimmed(!s.groupOn[static_cast<std::size_t>(i / kSlotsPerGroup)]);
        used_[si] = SlotRow::isUsed(s.slots[si]);
    }
    for (int t = 0; t < kNumTabs; ++t)
        tabs_[static_cast<std::size_t>(t)]->setContent(tabTitle(t), tabBadge(t), t == tab_,
                                                        t < kNumGroups && s.groupOn[static_cast<std::size_t>(t)]);

    std::vector<int> visible;
    for (int i = 0; i < kNumSlots; ++i)
        if (tab_ == kAllTab ? used_[static_cast<std::size_t>(i)] : i / kSlotsPerGroup == tab_)
            visible.push_back(i);
    if (visible != visible_)
    {
        visible_ = std::move(visible);
        layoutRows();
    }
}

void MatrixPanel::layoutRows()
{
    const int w = std::max(0, viewport_.getMaximumVisibleWidth());
    int y = 0;
    for (auto& r : rows_)
        r->setVisible(false);
    for (int slot : visible_)
    {
        auto& r = *rows_[static_cast<std::size_t>(slot)];
        r.setBounds(0, y, w, kRowHeight);
        r.setVisible(true);
        y += kRowHeight;
    }
    content_.setSize(w, std::max(y, viewport_.getMaximumVisibleHeight()));
}

void MatrixPanel::rowChanged(int slot, const ModSlot& m)
{
    processor_.setSlot(slot, m);
    refresh();
    if (onSlotChanged)
        onSlotChanged(slot, m);
}

void MatrixPanel::beginRename(int group)
{
    if (group < 0 || group >= kNumGroups)
        return;
    finishRename(false);
    renaming_ = group;
    renameEditor_ = std::make_unique<juce::TextEditor>();
    auto& ed = *renameEditor_;
    ed.setFont(juce::Font(panel::mono(11.0f)));
    ed.setColour(juce::TextEditor::backgroundColourId, panel::kLcd);
    ed.setColour(juce::TextEditor::textColourId, panel::kAmber);
    ed.setColour(juce::TextEditor::outlineColourId, panel::kAccent);
    ed.setColour(juce::TextEditor::focusedOutlineColourId, panel::kAccent);
    ed.setInputRestrictions(kMaxGroupNameLength);
    ed.setText(names_[static_cast<std::size_t>(group)], false);
    ed.onReturnKey = [this] { finishRename(true); };
    ed.onEscapeKey = [this] { finishRename(false); };
    ed.onFocusLost = [this] { finishRename(true); };
    ed.setBounds(tabs_[static_cast<std::size_t>(group)]->getBounds());
    addAndMakeVisible(ed);
    ed.selectAll();
    ed.grabKeyboardFocus();
}

void MatrixPanel::finishRename(bool commit)
{
    if (renameEditor_ == nullptr)
        return;
    const juce::String text = renameEditor_->getText();
    const int group = renaming_;
    renaming_ = -1;
    removeChildComponent(renameEditor_.get());
    retiredEditor_ = std::move(renameEditor_); // may be running one of its own callbacks
    if (commit && group >= 0)
        processor_.setGroupName(group, text);
    refresh();
}

void MatrixPanel::resized()
{
    auto r = getLocalBounds();
    auto strip = r.removeFromTop(kTabHeight);
    constexpr int gap = 4;
    const int tabW = std::min(150, (strip.getWidth() - gap * (kNumTabs - 1)) / kNumTabs);
    for (int t = 0; t < kNumTabs; ++t)
    {
        tabs_[static_cast<std::size_t>(t)]->setBounds(strip.removeFromLeft(tabW));
        strip.removeFromLeft(gap);
    }
    if (renameEditor_ != nullptr && renaming_ >= 0)
        renameEditor_->setBounds(tabs_[static_cast<std::size_t>(renaming_)]->getBounds());
    r.removeFromTop(2);
    viewport_.setBounds(r);
    layoutRows();
}

} // namespace dd::ui
