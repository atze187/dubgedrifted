#pragma once
#include <array>
#include <functional>
#include <memory>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/SlotRow.h"

namespace dd::ui {

// A tab header of the matrix: name, badge with the number of used slots and (groups only) the group
// switch. A click selects the tab, a double click on a group tab starts the rename.
class MatrixTab final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MatrixTab(bool isGroup);

    void setContent(const juce::String& title, int badge, bool selected, bool groupOn);

    std::function<void()> onSelect;
    std::function<void()> onRename;
    std::function<void(bool on)> onGroupSwitch;

    juce::TextButton& groupSwitch() { return switch_; }
    const juce::String& title() const { return title_; }
    int badge() const { return badge_; }
    juce::Rectangle<int> titleBounds() const;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

private:
    const bool isGroup_;
    juce::String title_;
    int badge_ = 0;
    bool selected_ = false;
    juce::TextButton switch_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MatrixTab)
};

// The modulation matrix: tabs A to D with eight slots each (renameable by double click, names live in
// PluginState::groupNames), a group switch and a badge per tab, and a fifth tab "ALLE" with only the used
// slots in slot order. 32 rows exist for the lifetime of the panel; a tab only shows and places some of
// them. All edits go to the processor (setSlot / setGroupOn / setGroupName: one lock section each, no
// reseed) or, for the amounts of slots 1..8, to the automatable parameters; refresh() takes the state back
// (the UI timer calls it, so changes from outside show up). The processor must outlive the panel.
//
// A slot is "used" when it has a source and a destination (see SlotRow::isUsed): the badge and the ALLE
// tab count switched-off slots too. The group switch is PluginState::groupOn, which the engine matrix
// applies (disabled groups route nothing; the slots stay as they are).
class MatrixPanel final : public juce::Component
{
public:
    static constexpr int kNumGroups = 4;
    static constexpr int kAllTab = 4;
    static constexpr int kNumTabs = 5;
    static constexpr int kRowHeight = 20;
    static constexpr int kTabHeight = 22;

    explicit MatrixPanel(DubgedriftedProcessor& processor);
    ~MatrixPanel() override;

    void setTab(int tab);
    int tab() const { return tab_; }
    // Slots shown by the current tab, in display order.
    const std::vector<int>& visibleSlots() const { return visible_; }
    SlotRow& row(int slot) { return *rows_[static_cast<std::size_t>(juce::jlimit(0, kNumSlots - 1, slot))]; }

    juce::String tabTitle(int tab) const;
    int tabBadge(int tab) const;
    juce::TextButton& groupSwitch(int group) { return tabs_[static_cast<std::size_t>(juce::jlimit(0, kNumGroups - 1, group))]->groupSwitch(); }
    MatrixTab& tabHeader(int tab) { return *tabs_[static_cast<std::size_t>(juce::jlimit(0, kNumTabs - 1, tab))]; }

    // Inline rename of group 0..3 (ignored for the ALLE tab). Enter / focus loss stores the name in the
    // plugin state, Escape keeps the old one.
    void beginRename(int group);
    juce::TextEditor* renameEditor() { return renameEditor_.get(); }

    // Takes the plugin state and the parameters into the rows and tabs.
    void refresh();

    // Reports every slot edit (after it was handed to the processor).
    std::function<void(int slot, const ModSlot&)> onSlotChanged;

    void resized() override;

private:
    void applyState(const PluginState& s);
    void layoutRows();
    void rowChanged(int slot, const ModSlot& m);
    void finishRename(bool commit);

    DubgedriftedProcessor& processor_;
    std::array<std::unique_ptr<SlotRow>, kNumSlots> rows_;
    std::array<std::unique_ptr<MatrixTab>, kNumTabs> tabs_;
    juce::Component content_;
    juce::Viewport viewport_;
    std::unique_ptr<juce::TextEditor> renameEditor_;
    std::unique_ptr<juce::TextEditor> retiredEditor_; // finished editors die on the next occasion, never inside their own callback
    int renaming_ = -1;
    int tab_ = 0;
    std::vector<int> visible_;
    std::array<bool, kNumSlots> used_{};
    std::array<juce::String, kNumGroups> names_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MatrixPanel)
};

} // namespace dd::ui
