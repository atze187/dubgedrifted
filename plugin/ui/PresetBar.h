#pragma once
#include <memory>
#include <optional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/presets/BankFormat.h"
#include "plugin/presets/BankStore.h"

namespace dd::ui {

// Preset bar in the editor header (one row): BANK field (chooses the bank the list shows and where
// SAVE AS goes by default; loads nothing), CATEGORY and TAG filters, SEARCH field, prev/next buttons,
// PRESET field (opens the filtered list; choosing an entry loads it), SAVE, SAVE AS and "..." (bank
// menu: new bank, import zip, export zip, delete preset, open folder).
//
// Banks: the built-in factory bank (kFactoryBankName, read-only, kept in memory) first, then the
// user banks of BankStore::listBanks() under DubgedriftedProcessor::presetRoot(). Only names from
// that list (or one the user just created through createBank's checks) reach the BankStore; the
// factory bank never does. A damaged bank shows its error in the PRESET field (non-modal), lists
// nothing and changes nothing.
//
// Loading goes through DubgedriftedProcessor::loadPreset (fade in the audio thread). With unsaved
// changes (DubgedriftedProcessor::hasUnsavedChanges, presetFingerprint of the whole sound) the bar
// asks first in its own row: SAVE / DISCARD / CANCEL. All file IO runs here on the message thread,
// file choosers are asynchronous.
class PresetBar final : public juce::Component, private juce::Timer
{
public:
    enum class Mode { Normal, ConfirmLoad, ConfirmDelete };
    enum class Answer { Save, Discard, Cancel };

    // What SAVE AS writes. bank: a listed user bank, or a new name (created after bankNameProblem).
    struct SaveDetails
    {
        juce::String bank, name;
        Category category = Category::Experimental;
        juce::StringArray tags;
        juce::String author, description;
        bool randomSeedOnLoad = false;
    };

    explicit PresetBar(DubgedriftedProcessor& proc);
    ~PresetBar() override;

    Mode mode() const { return mode_; }

    // --- banks
    // Factory (when the embedded bank parses) first, then the user banks.
    juce::StringArray bankNames() const;
    juce::String selectedBank() const { return selectedBank_; }
    bool selectedBankReadOnly() const;
    // Only a listed bank is taken (its listed spelling, case-insensitive match); re-reads its presets.
    void selectBank(const juce::String& bank);
    // Re-reads the bank list and the selected bank (also done when a menu opens).
    void reloadLists();

    // --- filters (narrow presetNames(); prev/next walk the filtered list)
    void setCategoryFilter(std::optional<Category> category);
    std::optional<Category> categoryFilter() const { return category_; }
    void setTagFilter(const juce::String& tag); // empty: any tag
    juce::String tagFilter() const { return tag_; }
    // Case-insensitive substring over name, tags, category name and author; empty: everything.
    void setSearchText(const juce::String& text);
    juce::String searchText() const { return search_; }
    // Presets of the selected bank that pass all filters, in bank order.
    juce::StringArray presetNames() const;
    // Every tag in the selected bank (first spelling, sorted case-insensitively).
    juce::StringArray tagSuggestions() const;

    // --- loading
    // The active preset (from the processor) when it belongs to the selected bank; empty otherwise.
    juce::String activePresetName() const;
    bool hasUnsavedChanges() const { return proc_.hasUnsavedChanges(); }
    // Loads a preset of the selected bank; with unsaved changes switches to ConfirmLoad instead.
    // Errors (missing preset, damaged bank) set message() and change nothing.
    void requestLoad(const juce::String& preset);
    // Next / previous entry of presetNames() after / before the active preset, wrapping around;
    // without an active preset in the list: the first / the last entry. Same guard as requestLoad.
    void loadNext();
    void loadPrevious();
    // Answer to ConfirmLoad. Save: saves in place when the active preset is in a writable bank (else
    // opens SAVE AS and loads after it succeeded), then loads. Discard: loads unless the sound changed
    // since the question. Cancel: nothing.
    void answerLoad(Answer answer);

    // --- saving
    // SAVE: overwrites the active preset in its user bank (keeping its metadata). A factory preset, a
    // read-only bank, no active preset or one no longer stored there: opens SAVE AS instead.
    void requestSave();
    // SAVE AS: opens the save dialog (a call-out box when the bar is on screen) with saveAsDefaults().
    void requestSaveAs();
    bool saveAsOpen() const { return saveAsOpen_; }
    SaveDetails saveAsDefaults() const;
    // OK in the dialog. Refuses (message(), false) the factory bank or a read-only bank, a bad bank or
    // preset name, a name already in the bank; creates a new bank first when the name is not listed.
    // On success the preset is active (not dirty), its bank selected; a load that waited for this save
    // runs now.
    bool submitSaveAs(const SaveDetails& details);
    void cancelSaveAs();

    // --- bank menu
    bool createBank(const juce::String& name); // bankNameProblem against the listed banks and "Factory"
    void exportBankTo(const juce::File& zip);  // the selected user bank
    void importBankFrom(const juce::File& zip);
    // Deleting asks first (ConfirmDelete); the factory or a read-only bank refuses.
    void requestDeleteActive();
    void answerDelete(bool remove);

    // Last error or hint (English); empty after a successful action.
    juce::String message() const { return message_; }

    juce::PopupMenu bankMenu() const;
    juce::PopupMenu categoryMenu() const;
    juce::PopupMenu tagMenu() const;
    juce::PopupMenu presetMenu() const;
    juce::PopupMenu moreMenu() const;

    // Updates fields (dirty marker, message timeout); the bar's own timer calls it at 4 Hz.
    void refresh();

    void resized() override;

private:
    class Field final : public juce::Button
    {
    public:
        Field();
        void setDisplay(const juce::String& shown, juce::Colour colour);
        juce::String shownText() const { return text_; }
        void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

    private:
        juce::String text_;
        juce::Colour colour_;
    };
    // Small button with a drawn glyph (text would be cut off at the smallest window size).
    class Glyph final : public juce::Button
    {
    public:
        enum class Kind { Prev, Next, More };
        explicit Glyph(Kind kind) : juce::Button({}), kind_(kind) {}
        void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

    private:
        Kind kind_;
    };
    class SaveDialog;
    class NameDialog;

    struct Pending
    {
        juce::String bank, preset, fingerprint; // fingerprint of the sound when asked
    };

    void timerCallback() override;
    void reloadPresets();
    const Bank* factory() const { return factory_ ? &*factory_ : nullptr; }
    bool isFactory(const juce::String& bank) const;
    // The preset `name` of the selected bank, read anew (user bank) or from memory (factory).
    std::optional<Preset> fetch(const juce::String& bank, const juce::String& name);
    void apply(const juce::String& bank, const Preset& preset);
    // Saves the active preset in place; false (without message) when that is not possible.
    bool saveInPlace();
    void openSaveAs(bool keepPending);
    void runPendingLoad();
    void walk(int direction);
    void setMessage(const juce::String& text, bool hint = false);
    bool passes(const Preset& p) const;
    void refuse(const juce::String& text);
    void updateView();
    void openMenu(juce::PopupMenu menu, juce::Component& target, std::function<void(int)> chosen);
    void chooseExportFile();
    void chooseImportFile();
    void openNewBankDialog();
    void showCallOut(std::unique_ptr<juce::Component> content, juce::Component& anchor);

    DubgedriftedProcessor& proc_;
    BankStore store_;
    std::optional<Bank> factory_;
    juce::StringArray userBanks_;
    juce::String selectedBank_;
    std::vector<Preset> presets_; // of the selected bank (metadata for the filters)
    juce::String bankError_;      // the selected bank cannot be read
    bool bankReadOnly_ = false;
    std::optional<Category> category_;
    juce::String tag_, search_;
    Mode mode_ = Mode::Normal;
    Pending pending_;
    bool saveAsOpen_ = false;
    bool loadAfterSave_ = false;
    juce::String message_;
    bool messageIsHint_ = false;
    juce::uint32 messageUntil_ = 0;
    juce::String deleteTarget_;

    Field bankField_, categoryField_, tagField_, presetField_;
    juce::TextEditor searchEditor_;
    Glyph prev_{Glyph::Kind::Prev}, next_{Glyph::Kind::Next}, more_{Glyph::Kind::More};
    juce::TextButton save_, saveAs_;
    juce::Label confirmText_;
    juce::TextButton confirmSave_, confirmDiscard_, confirmCancel_;
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::Component::SafePointer<juce::CallOutBox> callOut_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBar)
};

} // namespace dd::ui
