#pragma once
#include <functional>
#include <memory>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/ModMatrix.h"

namespace dd::ui {

// One matrix slot as a row: number (click switches the slot on/off, double click clears the row), source,
// amount (bipolar segment slider, -100..+100 %), destination (menu grouped by block), amount-mod source
// and the polarity switch of the source. A row is bound to one slot for its lifetime.
//
// The amount of slots 1..8 is the automatable host parameter (slider attachment); the amount of slots
// 9..32 lives in the plugin state only. A row reports edits through onChanged with the slot as the user
// sees it; for slots 1..8 an amount edit goes to the parameter only and does not fire onChanged.
// A slot that becomes complete (source and destination set) switches itself on.
class SlotRow final : public juce::Component
{
public:
    static constexpr int kNoneId = 1;        // menu id of "no destination"
    static constexpr int kFirstTargetId = 2; // menu id of target t is kFirstTargetId + t

    SlotRow(juce::AudioProcessorValueTreeState& apvts, int slot);
    ~SlotRow() override;

    int slot() const { return slot_; }
    // A slot is used (occupied) when it has a source and a destination, whether switched on or not.
    static bool isUsed(const ModSlot& s);
    static const char* sourceName(Source s);
    static juce::PopupMenu buildDestinationMenu(Target current);

    // Shows a slot (no callbacks). The amount of slots 1..8 stays with the parameter.
    void setValue(const ModSlot& s);
    // The slot as shown (the amount comes from the slider).
    ModSlot value() const;
    void setDimmed(bool dimmed);

    std::function<void(int slot, const ModSlot&)> onChanged;

    // Row actions (the menu item and the double click call these).
    void chooseDestination(Target t);
    void doubleClicked();

    juce::TextButton& numberButton() { return number_; }
    juce::ComboBox& sourceCombo() { return source_; }
    juce::Slider& amountSlider() { return amount_; }
    juce::TextButton& destinationButton() { return destination_; }
    juce::ComboBox& amountModCombo() { return amountMod_; }
    juce::TextButton& polarityButton() { return polarity_; }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void mouseDoubleClick(const juce::MouseEvent&) override { doubleClicked(); }

private:
    void emitChanged();
    void showDestinationMenu();
    void updateDestinationText();
    void updatePolarityText();

    const int slot_;
    bool refreshing_ = false;
    bool used_ = false;
    bool dimmed_ = false;
    Target target_ = Target::Count;

    juce::TextButton number_;
    juce::ComboBox source_;
    juce::Slider amount_;
    juce::TextButton destination_;
    juce::ComboBox amountMod_;
    juce::TextButton polarity_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment_; // slots 1..8 only

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlotRow)
};

} // namespace dd::ui
