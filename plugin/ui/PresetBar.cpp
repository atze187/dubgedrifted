#include "plugin/ui/PresetBar.h"
#include <algorithm>
#include <utility>
#include "plugin/presets/BankArchive.h"
#include "plugin/presets/FactoryBank.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
using namespace panel;

constexpr juce::uint32 kMessageShowMs = 5000;
constexpr int kTimerHz = 4;
const char* const kNewBankSuggestion = "My Presets";

juce::String utf8(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }

float fontFor(int height) { return std::clamp(static_cast<float>(height) * 0.55f, 9.0f, 12.0f); }

void styleEditor(juce::TextEditor& editor, float font = 11.0f)
{
    editor.setFont(mono(font));
    editor.setIndents(6, 0);
    editor.setJustification(juce::Justification::centredLeft);
    editor.setColour(juce::TextEditor::backgroundColourId, kLcd);
    editor.setColour(juce::TextEditor::textColourId, kAmber);
    editor.setColour(juce::TextEditor::outlineColourId, kEdge);
    editor.setColour(juce::TextEditor::focusedOutlineColourId, kEdgeLight);
    editor.setColour(juce::TextEditor::highlightColourId, kAccent.withAlpha(0.4f));
    editor.setColour(juce::CaretComponent::caretColourId, kAmber);
}

void styleCaption(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(mono(10.0f));
    label.setColour(juce::Label::textColourId, kDim);
    label.setJustificationType(juce::Justification::centredLeft);
    label.setBorderSize(juce::BorderSize<int>(0));
}

void styleCombo(juce::ComboBox& box)
{
    box.setColour(juce::ComboBox::backgroundColourId, kLcd);
    box.setColour(juce::ComboBox::textColourId, kAmber);
    box.setColour(juce::ComboBox::outlineColourId, kEdge);
    box.setColour(juce::ComboBox::arrowColourId, kDim);
    box.setColour(juce::ComboBox::focusedOutlineColourId, kEdgeLight);
}

juce::String joinTags(const juce::StringArray& tags) { return tags.joinIntoString(", "); }

juce::StringArray splitTags(const juce::String& text)
{
    juce::StringArray tags;
    tags.addTokens(text, ",", "");
    tags.trim();
    tags.removeEmptyStrings();
    return sanitizeTags(tags);
}

const Preset* findPreset(const std::vector<Preset>& presets, const juce::String& name)
{
    const auto clean = sanitizeName(name, kMaxPresetNameLength);
    for (const auto& p : presets)
        if (p.name.equalsIgnoreCase(clean))
            return &p;
    return nullptr;
}
} // namespace

// ---------------------------------------------------------------------------------------------
// Field: LCD-style readout that opens a list.

PresetBar::Field::Field() : juce::Button({}) {}

void PresetBar::Field::setDisplay(const juce::String& shown, juce::Colour colour)
{
    if (shown == text_ && colour == colour_)
        return;
    text_ = shown;
    colour_ = colour;
    repaint();
}

void PresetBar::Field::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(kLcd);
    g.fillRect(r);
    g.setColour(highlighted || down ? kEdgeLight : kEdge);
    g.drawRect(r, 1.0f);

    auto area = getLocalBounds().reduced(5, 0);
    {
        const auto arrow = area.removeFromRight(8).toFloat();
        const float cx = arrow.getCentreX(), cy = arrow.getCentreY();
        juce::Path tri;
        tri.addTriangle(cx - 3.0f, cy - 1.5f, cx + 3.0f, cy - 1.5f, cx, cy + 2.0f);
        g.setColour(highlighted ? kText : kDim);
        g.fillPath(tri);
    }
    g.setColour(colour_);
    g.setFont(mono(fontFor(getHeight())));
    g.drawFittedText(text_, area.withTrimmedRight(3), juce::Justification::centredLeft, 1, 0.8f);
}

void PresetBar::Glyph::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), highlighted, down);
    const auto c = getLocalBounds().toFloat().getCentre();
    const float s = std::clamp(static_cast<float>(getHeight()) * 0.18f, 2.5f, 4.5f);
    g.setColour(isEnabled() ? kText : kDim);
    juce::Path p;
    switch (kind_)
    {
    case Kind::Prev: p.addTriangle(c.x + s * 0.7f, c.y - s, c.x + s * 0.7f, c.y + s, c.x - s * 0.8f, c.y); break;
    case Kind::Next: p.addTriangle(c.x - s * 0.7f, c.y - s, c.x - s * 0.7f, c.y + s, c.x + s * 0.8f, c.y); break;
    case Kind::More:
        for (int i = -1; i <= 1; ++i)
            p.addEllipse(c.x + static_cast<float>(i) * s * 1.3f - s * 0.35f, c.y - s * 0.35f, s * 0.7f, s * 0.7f);
        break;
    }
    g.fillPath(p);
}

// ---------------------------------------------------------------------------------------------
// SAVE AS dialog (in a call-out box). Talks to the bar only through submitSaveAs / cancelSaveAs.

class PresetBar::SaveDialog final : public juce::Component
{
public:
    SaveDialog(PresetBar& bar, const SaveDetails& d, const juce::StringArray& userBanks, const juce::StringArray& tags)
        : bar_(&bar), suggestions_(tags)
    {
        for (auto [label, text] : {std::pair{&bankCaption_, "BANK"}, std::pair{&nameCaption_, "NAME"},
                                   std::pair{&categoryCaption_, "CATEGORY"}, std::pair{&tagsCaption_, "TAGS"},
                                   std::pair{&authorCaption_, "AUTHOR"}, std::pair{&descriptionCaption_, "INFO"}})
        {
            styleCaption(*label, text);
            addAndMakeVisible(*label);
        }
        styleCombo(bank_);
        bank_.setEditableText(true);
        bank_.addItemList(userBanks, 1);
        bank_.setText(d.bank, juce::dontSendNotification);
        bank_.setTooltip("User bank to save into; type a new name to create a bank (the factory bank is read-only)");
        addAndMakeVisible(bank_);

        styleCombo(category_);
        for (int i = 0; i < kNumCategories; ++i)
            category_.addItem(categoryName(static_cast<Category>(i)), i + 1);
        category_.setSelectedId(static_cast<int>(d.category) + 1, juce::dontSendNotification);
        addAndMakeVisible(category_);

        for (auto* e : {&name_, &tags_, &author_, &description_})
        {
            styleEditor(*e);
            addAndMakeVisible(*e);
        }
        name_.setInputRestrictions(kMaxPresetNameLength);
        name_.setText(d.name, false);
        tags_.setText(joinTags(d.tags), false);
        tags_.setTextToShowWhenEmpty("comma separated", kDim);
        author_.setInputRestrictions(kMaxAuthorLength);
        author_.setText(d.author, false);
        description_.setMultiLine(true, true);
        description_.setReturnKeyStartsNewLine(true);
        description_.setJustification(juce::Justification::topLeft);
        description_.setInputRestrictions(kMaxDescriptionLength);
        description_.setText(d.description, false);
        name_.onReturnKey = [this] { submit(); };
        name_.onEscapeKey = [this] { close(); };

        addTag_.setButtonText("+");
        addTag_.setTooltip("Add a tag used in this bank");
        addTag_.onClick = [this] { openTagMenu(); };
        addAndMakeVisible(addTag_);

        random_.setButtonText("RANDOM SEED ON LOAD");
        random_.setToggleState(d.randomSeedOnLoad, juce::dontSendNotification);
        random_.setTooltip("On: every load starts with a new seed. Off: the stored seed (same result each load)");
        random_.setColour(juce::ToggleButton::textColourId, kText);
        random_.setColour(juce::ToggleButton::tickColourId, kAccent);
        random_.setColour(juce::ToggleButton::tickDisabledColourId, kDim);
        addAndMakeVisible(random_);

        message_.setFont(mono(10.0f));
        message_.setColour(juce::Label::textColourId, kWarn);
        message_.setJustificationType(juce::Justification::centredLeft);
        message_.setMinimumHorizontalScale(0.7f);
        addAndMakeVisible(message_);

        ok_.setButtonText("SAVE");
        ok_.setColour(juce::TextButton::buttonColourId, kAccent);
        ok_.setColour(juce::TextButton::textColourOffId, kWindow);
        ok_.onClick = [this] { submit(); };
        cancel_.setButtonText("CANCEL");
        cancel_.onClick = [this] { close(); };
        addAndMakeVisible(ok_);
        addAndMakeVisible(cancel_);
        setSize(400, 292);
    }

    ~SaveDialog() override
    {
        if (!submitted_ && bar_ != nullptr)
            bar_->cancelSaveAs();
    }

    void paint(juce::Graphics& g) override { g.fillAll(kStrip); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        const auto row = [&area](int h) {
            auto r = area.removeFromTop(h);
            area.removeFromTop(6);
            return r;
        };
        const auto split = [](juce::Rectangle<int> r, juce::Label& caption) {
            caption.setBounds(r.removeFromLeft(70));
            return r;
        };
        bank_.setBounds(split(row(22), bankCaption_));
        name_.setBounds(split(row(22), nameCaption_));
        category_.setBounds(split(row(22), categoryCaption_));
        auto tagsRow = split(row(22), tagsCaption_);
        addTag_.setBounds(tagsRow.removeFromRight(24));
        tagsRow.removeFromRight(4);
        tags_.setBounds(tagsRow);
        author_.setBounds(split(row(22), authorCaption_));
        description_.setBounds(split(row(44), descriptionCaption_));
        random_.setBounds(row(22).withTrimmedLeft(66));
        auto buttons = area.removeFromBottom(24);
        cancel_.setBounds(buttons.removeFromRight(72));
        buttons.removeFromRight(6);
        ok_.setBounds(buttons.removeFromRight(64));
        buttons.removeFromRight(6);
        message_.setBounds(buttons);
    }

private:
    void submit()
    {
        if (bar_ == nullptr)
            return;
        SaveDetails d;
        d.bank = bank_.getText().trim();
        d.name = name_.getText();
        d.category = static_cast<Category>(std::clamp(category_.getSelectedId() - 1, 0, kNumCategories - 1));
        d.tags = splitTags(tags_.getText());
        d.author = author_.getText();
        d.description = description_.getText();
        d.randomSeedOnLoad = random_.getToggleState();
        if (bar_->submitSaveAs(d))
        {
            submitted_ = true;
            close();
            return;
        }
        message_.setText(bar_->message(), juce::dontSendNotification);
        message_.setTooltip(bar_->message());
    }

    void close()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    void openTagMenu()
    {
        juce::PopupMenu menu;
        const auto current = splitTags(tags_.getText());
        if (suggestions_.isEmpty())
            menu.addItem(1, "No tags in this bank", false);
        for (int i = 0; i < suggestions_.size(); ++i)
            menu.addItem(i + 1, suggestions_[i], !current.contains(suggestions_[i], true));
        juce::Component::SafePointer<SaveDialog> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addTag_), [safe](int id) {
            if (safe == nullptr || id <= 0 || id > safe->suggestions_.size())
                return;
            auto tags = splitTags(safe->tags_.getText());
            tags.add(safe->suggestions_[id - 1]);
            safe->tags_.setText(joinTags(sanitizeTags(tags)), false);
        });
    }

    juce::Component::SafePointer<PresetBar> bar_;
    juce::StringArray suggestions_;
    bool submitted_ = false;
    juce::Label bankCaption_, nameCaption_, categoryCaption_, tagsCaption_, authorCaption_, descriptionCaption_;
    juce::ComboBox bank_, category_;
    juce::TextEditor name_, tags_, author_, description_;
    juce::TextButton addTag_, ok_, cancel_;
    juce::ToggleButton random_;
    juce::Label message_;
};

// ---------------------------------------------------------------------------------------------
// "New bank" dialog.

class PresetBar::NameDialog final : public juce::Component
{
public:
    explicit NameDialog(PresetBar& bar) : bar_(&bar)
    {
        styleCaption(caption_, "NEW BANK");
        addAndMakeVisible(caption_);
        styleEditor(name_);
        name_.setInputRestrictions(kMaxBankNameLength);
        name_.setTextToShowWhenEmpty("Bank name", kDim);
        name_.onReturnKey = [this] { submit(); };
        name_.onEscapeKey = [this] { close(); };
        addAndMakeVisible(name_);
        message_.setFont(mono(10.0f));
        message_.setColour(juce::Label::textColourId, kWarn);
        message_.setMinimumHorizontalScale(0.7f);
        addAndMakeVisible(message_);
        ok_.setButtonText("CREATE");
        ok_.onClick = [this] { submit(); };
        cancel_.setButtonText("CANCEL");
        cancel_.onClick = [this] { close(); };
        addAndMakeVisible(ok_);
        addAndMakeVisible(cancel_);
        setSize(300, 92);
    }

    void paint(juce::Graphics& g) override { g.fillAll(kStrip); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto top = area.removeFromTop(22);
        caption_.setBounds(top.removeFromLeft(70));
        name_.setBounds(top);
        area.removeFromTop(8);
        auto buttons = area.removeFromTop(24);
        cancel_.setBounds(buttons.removeFromRight(72));
        buttons.removeFromRight(6);
        ok_.setBounds(buttons.removeFromRight(70));
        buttons.removeFromRight(6);
        message_.setBounds(buttons);
    }

private:
    void submit()
    {
        if (bar_ == nullptr)
            return;
        if (bar_->createBank(name_.getText()))
        {
            close();
            return;
        }
        message_.setText(bar_->message(), juce::dontSendNotification);
        message_.setTooltip(bar_->message());
    }

    void close()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    juce::Component::SafePointer<PresetBar> bar_;
    juce::Label caption_, message_;
    juce::TextEditor name_;
    juce::TextButton ok_, cancel_;
};

// ---------------------------------------------------------------------------------------------

PresetBar::PresetBar(DubgedriftedProcessor& proc) : proc_(proc), store_(proc.presetRoot())
{
    if (auto banks = loadFactoryBanks(); !banks.empty())
        factory_ = std::move(banks.front());

    bankField_.setTooltip("Bank (choosing one loads nothing)");
    bankField_.onClick = [this] {
        reloadLists();
        openMenu(bankMenu(), bankField_, [this, names = bankNames()](int id) {
            if (id > 0 && id <= names.size())
                selectBank(names[id - 1]);
        });
    };
    categoryField_.setTooltip("Show only presets of one category");
    categoryField_.onClick = [this] {
        openMenu(categoryMenu(), categoryField_, [this](int id) {
            if (id == 1)
                setCategoryFilter(std::nullopt);
            else if (id >= 2 && id < 2 + kNumCategories)
                setCategoryFilter(static_cast<Category>(id - 2));
        });
    };
    tagField_.setTooltip("Show only presets with this tag");
    tagField_.onClick = [this] {
        reloadPresets();
        openMenu(tagMenu(), tagField_, [this, tags = tagSuggestions()](int id) {
            if (id == 1)
                setTagFilter({});
            else if (id >= 2 && id - 2 < tags.size())
                setTagFilter(tags[id - 2]);
        });
    };
    presetField_.onClick = [this] {
        reloadLists();
        openMenu(presetMenu(), presetField_, [this, bank = selectedBank_, names = presetNames()](int id) {
            // The list belongs to the bank selected when it opened.
            if (id > 0 && id <= names.size() && selectedBank_ == bank)
                requestLoad(names[id - 1]);
        });
    };
    for (auto* f : {&bankField_, &categoryField_, &tagField_, &presetField_})
        addAndMakeVisible(*f);

    styleEditor(searchEditor_);
    searchEditor_.setTextToShowWhenEmpty("SEARCH", kDim);
    searchEditor_.setTooltip("Search name, tags, category and author");
    searchEditor_.onTextChange = [this] { setSearchText(searchEditor_.getText()); };
    searchEditor_.onEscapeKey = [this] { setSearchText({}); };
    addAndMakeVisible(searchEditor_);

    prev_.setTooltip("Previous preset in the list");
    prev_.onClick = [this] { loadPrevious(); };
    next_.setTooltip("Next preset in the list");
    next_.onClick = [this] { loadNext(); };
    save_.setButtonText("SAVE");
    save_.setTooltip("Overwrite the active preset (factory presets: save a copy)");
    save_.setColour(juce::TextButton::buttonColourId, kAccent);
    save_.setColour(juce::TextButton::textColourOffId, kWindow);
    save_.onClick = [this] { requestSave(); };
    saveAs_.setButtonText("SAVE AS");
    saveAs_.setTooltip("Save as a new preset (name, category, tags, author, seed mode)");
    saveAs_.onClick = [this] { requestSaveAs(); };
    more_.setTooltip("Banks: new, import, export, delete preset, open folder");
    more_.onClick = [this] {
        reloadLists();
        openMenu(moreMenu(), more_, [this](int id) {
            switch (id)
            {
            case 1: openNewBankDialog(); break;
            case 2: chooseImportFile(); break;
            case 3: chooseExportFile(); break;
            case 4: requestDeleteActive(); break;
            case 5:
                if (!store_.root().createDirectory().wasOk() || !store_.root().startAsProcess())
                    refuse("The preset folder could not be opened.");
                break;
            default: break;
            }
        });
    };
    for (juce::Button* b : {static_cast<juce::Button*>(&prev_), static_cast<juce::Button*>(&next_), static_cast<juce::Button*>(&save_),
                            static_cast<juce::Button*>(&saveAs_), static_cast<juce::Button*>(&more_)})
        addAndMakeVisible(*b);

    confirmText_.setFont(mono(10.0f));
    confirmText_.setMinimumHorizontalScale(0.6f);
    confirmText_.setColour(juce::Label::textColourId, kWarn);
    confirmText_.setJustificationType(juce::Justification::centredRight);
    confirmSave_.setButtonText("SAVE");
    confirmSave_.onClick = [this] { answerLoad(Answer::Save); };
    confirmDiscard_.onClick = [this] {
        if (mode_ == Mode::ConfirmDelete)
            answerDelete(true);
        else
            answerLoad(Answer::Discard);
    };
    confirmCancel_.setButtonText("CANCEL");
    confirmCancel_.onClick = [this] {
        if (mode_ == Mode::ConfirmDelete)
            answerDelete(false);
        else
            answerLoad(Answer::Cancel);
    };
    for (juce::Component* c : {static_cast<juce::Component*>(&confirmText_), static_cast<juce::Component*>(&confirmSave_),
                               static_cast<juce::Component*>(&confirmDiscard_), static_cast<juce::Component*>(&confirmCancel_)})
        addChildComponent(*c);

    reloadLists();
    updateView();
    startTimerHz(kTimerHz);
}

PresetBar::~PresetBar()
{
    stopTimer();
    if (callOut_ != nullptr)
        delete callOut_.getComponent(); // its content only holds a SafePointer to this bar
}

void PresetBar::timerCallback()
{
    if (isShowing())
        refresh();
}

void PresetBar::refresh() { updateView(); }

// ---------------------------------------------------------------------------------------------
// Banks

bool PresetBar::isFactory(const juce::String& bank) const
{
    return factory_.has_value() && bank.equalsIgnoreCase(kFactoryBankName);
}

juce::StringArray PresetBar::bankNames() const
{
    juce::StringArray names;
    if (factory_)
        names.add(kFactoryBankName);
    names.addArray(userBanks_);
    return names;
}

bool PresetBar::selectedBankReadOnly() const { return isFactory(selectedBank_) || bankReadOnly_; }

void PresetBar::reloadLists()
{
    userBanks_ = store_.listBanks(); // never lists a folder named like the factory bank
    const auto names = bankNames();
    if (const int i = names.indexOf(selectedBank_, true); i >= 0 && selectedBank_.isNotEmpty())
        selectedBank_ = names[i];
    else if (const int a = names.indexOf(proc_.activePreset().bank, true); a >= 0)
        selectedBank_ = names[a];
    else
        selectedBank_ = names.isEmpty() ? juce::String() : names[0];
    reloadPresets();
}

void PresetBar::reloadPresets()
{
    presets_.clear();
    bankError_.clear();
    bankReadOnly_ = false;
    if (selectedBank_.isEmpty())
        return;
    if (isFactory(selectedBank_))
    {
        presets_ = factory_->presets;
        bankReadOnly_ = true;
        return;
    }
    const auto parsed = store_.readBank(selectedBank_);
    if (const auto r = store_.checkBank(selectedBank_, parsed); !r.ok())
    {
        bankError_ = r.message;
        return;
    }
    presets_ = parsed.bank->presets;
    bankReadOnly_ = parsed.bank->readOnly;
}

void PresetBar::selectBank(const juce::String& bank)
{
    userBanks_ = store_.listBanks();
    const auto names = bankNames();
    const int i = names.indexOf(bank, true);
    if (i < 0)
        return;
    selectedBank_ = names[i];
    setMessage({});
    reloadPresets();
    if (bankError_.isNotEmpty())
        setMessage(bankError_);
    updateView();
}

// ---------------------------------------------------------------------------------------------
// Filters

bool PresetBar::passes(const Preset& p) const
{
    if (category_ && p.category != *category_)
        return false;
    if (tag_.isNotEmpty() && !p.tags.contains(tag_, true))
        return false;
    const auto query = search_.trim();
    if (query.isEmpty())
        return true;
    if (p.name.containsIgnoreCase(query) || categoryName(p.category).containsIgnoreCase(query)
        || p.author.containsIgnoreCase(query))
        return true;
    for (const auto& t : p.tags)
        if (t.containsIgnoreCase(query))
            return true;
    return false;
}

void PresetBar::setCategoryFilter(std::optional<Category> category)
{
    category_ = category;
    updateView();
}

void PresetBar::setTagFilter(const juce::String& tag)
{
    tag_ = tag.trim();
    updateView();
}

void PresetBar::setSearchText(const juce::String& text)
{
    search_ = text;
    if (searchEditor_.getText() != text)
        searchEditor_.setText(text, false);
    updateView();
}

juce::StringArray PresetBar::presetNames() const
{
    juce::StringArray names;
    for (const auto& p : presets_)
        if (passes(p))
            names.add(p.name);
    return names;
}

juce::StringArray PresetBar::tagSuggestions() const
{
    juce::StringArray tags;
    for (const auto& p : presets_)
        for (const auto& t : p.tags)
            tags.addIfNotAlreadyThere(t, true);
    tags.sort(true);
    return tags;
}

// ---------------------------------------------------------------------------------------------
// Loading

juce::String PresetBar::activePresetName() const
{
    const auto a = proc_.activePreset();
    return a.name.isNotEmpty() && a.bank.equalsIgnoreCase(selectedBank_) ? a.name : juce::String();
}

std::optional<Preset> PresetBar::fetch(const juce::String& bank, const juce::String& name)
{
    if (isFactory(bank))
    {
        if (const auto* p = findPreset(factory_->presets, name))
            return *p;
        refuse("The preset does not exist in this bank.");
        return std::nullopt;
    }
    // Only a listed bank name reaches the store (listBanks spelling).
    const auto listed = store_.listBanks();
    const int i = listed.indexOf(bank, true);
    if (i < 0)
    {
        refuse("The bank does not exist.");
        return std::nullopt;
    }
    const auto loaded = store_.loadPreset(listed[i], name);
    if (!loaded.result.ok())
    {
        refuse(loaded.result.message);
        return std::nullopt;
    }
    return loaded.preset;
}

void PresetBar::apply(const juce::String& bank, const Preset& preset)
{
    proc_.loadPreset(preset, bank);
    selectedBank_ = bank;
    setMessage({});
    reloadPresets();
    updateView();
}

void PresetBar::requestLoad(const juce::String& preset)
{
    if (mode_ != Mode::Normal)
        return;
    const auto bank = selectedBank_;
    const auto loaded = fetch(bank, preset);
    if (!loaded)
        return;
    if (proc_.hasUnsavedChanges())
    {
        pending_ = {bank, loaded->name, proc_.currentFingerprint()};
        mode_ = Mode::ConfirmLoad;
        setMessage({});
        updateView();
        return;
    }
    apply(bank, *loaded);
}

void PresetBar::walk(int direction)
{
    if (mode_ != Mode::Normal)
        return;
    const auto names = presetNames();
    if (names.isEmpty())
    {
        refuse(bankError_.isNotEmpty() ? bankError_ : juce::String("No preset matches the filters."));
        return;
    }
    const int n = names.size();
    const int i = names.indexOf(activePresetName(), true);
    const int target = i < 0 ? (direction > 0 ? 0 : n - 1) : (i + direction + n) % n;
    requestLoad(names[target]);
}

void PresetBar::loadNext() { walk(+1); }

void PresetBar::loadPrevious() { walk(-1); }

void PresetBar::answerLoad(Answer answer)
{
    if (mode_ != Mode::ConfirmLoad)
        return;
    mode_ = Mode::Normal;
    switch (answer)
    {
    case Answer::Cancel:
        pending_ = {};
        updateView();
        return;
    case Answer::Discard:
        // The answer covers only the sound the user was asked about.
        if (proc_.currentFingerprint() != pending_.fingerprint)
        {
            pending_ = {};
            refuse("Not loaded: the sound changed in the meantime.");
            return;
        }
        runPendingLoad();
        return;
    case Answer::Save:
        if (saveInPlace())
            runPendingLoad();
        else
            openSaveAs(true); // loads after a successful SAVE AS
        return;
    }
}

void PresetBar::runPendingLoad()
{
    const auto asked = std::exchange(pending_, {});
    if (asked.preset.isEmpty())
        return;
    if (const auto p = fetch(asked.bank, asked.preset))
        apply(asked.bank, *p);
}

// ---------------------------------------------------------------------------------------------
// Saving

bool PresetBar::saveInPlace()
{
    const auto a = proc_.activePreset();
    if (a.name.isEmpty() || isFactory(a.bank))
        return false;
    const auto listed = store_.listBanks();
    const int i = listed.indexOf(a.bank, true);
    if (i < 0)
        return false;
    const auto bank = listed[i];
    const auto parsed = store_.readBank(bank);
    if (!store_.checkBank(bank, parsed).ok() || parsed.bank->readOnly)
        return false;
    const auto* existing = findPreset(parsed.bank->presets, a.name);
    if (existing == nullptr)
        return false;

    auto preset = proc_.captureCurrent(existing->name, existing->category, existing->tags, existing->author,
                                       existing->description);
    preset.nksPages = existing->nksPages;
    if (const auto r = store_.savePreset(bank, preset, true); !r.ok())
    {
        setMessage(r.message);
        return false;
    }
    proc_.setActivePreset(bank, existing->name);
    selectedBank_ = bank;
    reloadPresets();
    setMessage("Saved: " + existing->name, true);
    updateView();
    return true;
}

void PresetBar::requestSave()
{
    if (mode_ != Mode::Normal)
        return;
    if (saveInPlace())
        return;
    if (isFactory(proc_.activePreset().bank))
        setMessage("Factory presets are read-only: save a copy in a user bank.", true);
    openSaveAs(false);
}

void PresetBar::requestSaveAs()
{
    if (mode_ != Mode::Normal)
        return;
    openSaveAs(false);
}

void PresetBar::openSaveAs(bool keepPending)
{
    if (!keepPending)
        pending_ = {};
    loadAfterSave_ = keepPending;
    saveAsOpen_ = true;
    if (isShowing())
    {
        reloadLists();
        showCallOut(std::make_unique<SaveDialog>(*this, saveAsDefaults(), userBanks_, tagSuggestions()), saveAs_);
    }
    updateView();
}

PresetBar::SaveDetails PresetBar::saveAsDefaults() const
{
    SaveDetails d;
    const auto a = proc_.activePreset();
    d.name = a.name.isNotEmpty() ? a.name : juce::String("New Preset");
    d.randomSeedOnLoad = proc_.getPluginState().randomSeedOnLoad;
    // Metadata of the active preset, when it can be found (factory in memory, user bank on disk).
    const Preset* source = nullptr;
    BankParseResult parsed;
    if (isFactory(a.bank))
        source = findPreset(factory_->presets, a.name);
    else if (const int i = userBanks_.indexOf(a.bank, true); i >= 0 && a.name.isNotEmpty())
    {
        parsed = store_.readBank(userBanks_[i]);
        if (parsed.bank)
            source = findPreset(parsed.bank->presets, a.name);
    }
    if (source != nullptr)
    {
        d.category = source->category;
        d.tags = source->tags;
        d.author = source->author;
        d.description = source->description;
    }
    // Target: the selected user bank when writable, else the first user bank, else a new one.
    if (!selectedBankReadOnly() && bankError_.isEmpty() && userBanks_.contains(selectedBank_, true))
        d.bank = selectedBank_;
    else if (!userBanks_.isEmpty())
        d.bank = userBanks_[0];
    else
        d.bank = kNewBankSuggestion;
    return d;
}

bool PresetBar::submitSaveAs(const SaveDetails& details)
{
    auto bank = details.bank.trim();
    if (bank.equalsIgnoreCase(kFactoryBankName))
    {
        refuse("The factory bank is read-only: choose or create a user bank.");
        return false;
    }
    auto listed = store_.listBanks();
    int i = listed.indexOf(bank, true);
    Bank target;
    if (i < 0)
    {
        if (const auto problem = bankNameProblem(bank, listed); problem.isNotEmpty())
        {
            refuse(problem);
            return false;
        }
    }
    else
    {
        bank = listed[i];
        const auto parsed = store_.readBank(bank);
        if (const auto r = store_.checkBank(bank, parsed); !r.ok())
        {
            refuse(r.message);
            return false;
        }
        if (parsed.bank->readOnly)
        {
            refuse("This bank is read-only: choose or create another bank.");
            return false;
        }
        target = *parsed.bank;
    }
    if (const auto problem = presetNameProblem(details.name, target); problem.isNotEmpty())
    {
        refuse(problem);
        return false;
    }
    if (i < 0)
    {
        if (const auto r = store_.createBank(bank); !r.ok())
        {
            refuse(r.message);
            return false;
        }
        listed = store_.listBanks();
        i = listed.indexOf(bank, true);
        if (i < 0)
        {
            refuse("The bank could not be created.");
            return false;
        }
        bank = listed[i];
    }

    // The seed mode is part of the sound: the saved preset carries it, and only after a successful save
    // does the live state take it too (same seed, no restart).
    const auto name = sanitizeName(details.name, kMaxPresetNameLength);
    auto preset = proc_.captureCurrent(name, details.category, sanitizeTags(details.tags),
                                       sanitizeName(details.author, kMaxAuthorLength), details.description);
    preset.state.randomSeedOnLoad = details.randomSeedOnLoad;
    if (const auto r = store_.savePreset(bank, preset, false); !r.ok())
    {
        refuse(r.message);
        return false;
    }
    if (auto state = proc_.getPluginState(); state.randomSeedOnLoad != details.randomSeedOnLoad)
    {
        state.randomSeedOnLoad = details.randomSeedOnLoad;
        proc_.setPluginState(state);
    }
    proc_.setActivePreset(bank, name);
    saveAsOpen_ = false;
    selectedBank_ = bank;
    reloadLists();
    setMessage("Saved: " + name, true);
    if (std::exchange(loadAfterSave_, false))
        runPendingLoad();
    updateView();
    return true;
}

void PresetBar::cancelSaveAs()
{
    saveAsOpen_ = false;
    loadAfterSave_ = false;
    pending_ = {};
    updateView();
}

// ---------------------------------------------------------------------------------------------
// Bank menu

bool PresetBar::createBank(const juce::String& name)
{
    const auto clean = name.trim();
    // bankNameProblem also reserves the factory name and rejects path parts.
    if (const auto problem = bankNameProblem(clean, store_.listBanks()); problem.isNotEmpty())
    {
        refuse(problem);
        return false;
    }
    if (const auto r = store_.createBank(clean); !r.ok())
    {
        refuse(r.message);
        return false;
    }
    selectBank(clean);
    setMessage("Bank created: " + clean, true);
    updateView();
    return true;
}

void PresetBar::exportBankTo(const juce::File& zip)
{
    const auto listed = store_.listBanks();
    const int i = listed.indexOf(selectedBank_, true);
    if (isFactory(selectedBank_) || i < 0)
    {
        refuse("Only user banks can be exported.");
        return;
    }
    if (const auto r = exportBank(store_, listed[i], zip); !r.ok())
    {
        refuse(r.message);
        return;
    }
    setMessage("Exported: " + zip.getFileName(), true);
    updateView();
}

void PresetBar::importBankFrom(const juce::File& zip)
{
    juce::String imported;
    if (const auto r = importBank(store_, zip, imported); !r.ok())
    {
        refuse(r.message);
        return;
    }
    selectBank(imported);
    setMessage("Imported: " + imported, true);
    updateView();
}

void PresetBar::requestDeleteActive()
{
    if (mode_ != Mode::Normal)
        return;
    const auto name = activePresetName();
    if (name.isEmpty())
    {
        refuse("No active preset in this bank.");
        return;
    }
    if (selectedBankReadOnly())
    {
        refuse(isFactory(selectedBank_) ? "Factory presets cannot be deleted." : "This bank is read-only.");
        return;
    }
    deleteTarget_ = name;
    mode_ = Mode::ConfirmDelete;
    setMessage({});
    updateView();
}

void PresetBar::answerDelete(bool remove)
{
    if (mode_ != Mode::ConfirmDelete)
        return;
    mode_ = Mode::Normal;
    const auto name = std::exchange(deleteTarget_, {});
    if (!remove)
    {
        updateView();
        return;
    }
    const auto listed = store_.listBanks();
    const int i = listed.indexOf(selectedBank_, true);
    if (isFactory(selectedBank_) || i < 0)
    {
        refuse("The preset cannot be deleted.");
        return;
    }
    if (const auto r = store_.deletePreset(listed[i], name); !r.ok())
    {
        refuse(r.message);
        return;
    }
    proc_.setActivePreset({}, {}); // the sound stays, it no longer belongs to a stored preset
    reloadPresets();
    setMessage("Deleted: " + name, true);
    updateView();
}

void PresetBar::openNewBankDialog() { showCallOut(std::make_unique<NameDialog>(*this), more_); }

void PresetBar::chooseExportFile()
{
    if (isFactory(selectedBank_) || selectedBank_.isEmpty())
    {
        refuse("Only user banks can be exported.");
        return;
    }
    const auto suggested = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(selectedBank_ + ".zip");
    chooser_ = std::make_unique<juce::FileChooser>("Export bank", suggested, "*.zip");
    juce::Component::SafePointer<PresetBar> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe](const juce::FileChooser& fc) {
                              const auto file = fc.getResult();
                              if (safe != nullptr && file != juce::File())
                                  safe->exportBankTo(file.hasFileExtension("zip") ? file : file.withFileExtension("zip"));
                          });
}

void PresetBar::chooseImportFile()
{
    chooser_ = std::make_unique<juce::FileChooser>("Import bank", juce::File(), "*.zip");
    juce::Component::SafePointer<PresetBar> safe(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe](const juce::FileChooser& fc) {
                              const auto file = fc.getResult();
                              if (safe != nullptr && file != juce::File())
                                  safe->importBankFrom(file);
                          });
}

void PresetBar::showCallOut(std::unique_ptr<juce::Component> content, juce::Component& anchor)
{
    if (callOut_ != nullptr)
        delete callOut_.getComponent();
    auto* parent = getTopLevelComponent();
    const auto area = parent != nullptr ? parent->getLocalArea(&anchor, anchor.getLocalBounds()) : anchor.getScreenBounds();
    callOut_ = &juce::CallOutBox::launchAsynchronously(std::move(content), area, parent);
}

// ---------------------------------------------------------------------------------------------
// Menus

juce::PopupMenu PresetBar::bankMenu() const
{
    juce::PopupMenu menu;
    const auto names = bankNames();
    if (names.isEmpty())
        menu.addItem(1, "No bank", false);
    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, isFactory(names[i]) ? names[i] + " (read-only)" : names[i], true, names[i] == selectedBank_);
    return menu;
}

juce::PopupMenu PresetBar::categoryMenu() const
{
    juce::PopupMenu menu;
    menu.addItem(1, "All categories", true, !category_.has_value());
    for (int i = 0; i < kNumCategories; ++i)
        menu.addItem(i + 2, categoryName(static_cast<Category>(i)), true, category_ == static_cast<Category>(i));
    return menu;
}

juce::PopupMenu PresetBar::tagMenu() const
{
    juce::PopupMenu menu;
    menu.addItem(1, "Any tag", true, tag_.isEmpty());
    const auto tags = tagSuggestions();
    for (int i = 0; i < tags.size(); ++i)
        menu.addItem(i + 2, tags[i], true, tags[i].equalsIgnoreCase(tag_));
    return menu;
}

juce::PopupMenu PresetBar::presetMenu() const
{
    juce::PopupMenu menu;
    const auto names = presetNames();
    if (names.isEmpty())
        menu.addItem(1, bankError_.isNotEmpty() ? bankError_ : juce::String("No preset matches"), false);
    const auto active = activePresetName();
    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, names[i], true, active.isNotEmpty() && names[i].equalsIgnoreCase(active));
    return menu;
}

juce::PopupMenu PresetBar::moreMenu() const
{
    const bool user = !isFactory(selectedBank_) && userBanks_.contains(selectedBank_, true);
    juce::PopupMenu menu;
    menu.addItem(1, utf8("New bank\xe2\x80\xa6"));
    menu.addItem(2, utf8("Import bank (zip)\xe2\x80\xa6"));
    menu.addItem(3, utf8("Export bank (zip)\xe2\x80\xa6"), user && bankError_.isEmpty());
    menu.addItem(4, "Delete preset", user && !bankReadOnly_ && activePresetName().isNotEmpty());
    menu.addSeparator();
    menu.addItem(5, "Open presets folder");
    return menu;
}

void PresetBar::openMenu(juce::PopupMenu menu, juce::Component& target, std::function<void(int)> chosen)
{
    updateView();
    juce::Component::SafePointer<PresetBar> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target),
                       [safe, chosen = std::move(chosen)](int id) {
                           if (safe != nullptr && id > 0)
                               chosen(id);
                       });
}

// ---------------------------------------------------------------------------------------------
// View

void PresetBar::setMessage(const juce::String& text, bool hint)
{
    message_ = text;
    messageIsHint_ = hint;
    messageUntil_ = text.isEmpty() ? 0 : juce::Time::getMillisecondCounter() + kMessageShowMs;
}

void PresetBar::refuse(const juce::String& text)
{
    setMessage(text);
    updateView();
}

void PresetBar::updateView()
{
    bankField_.setDisplay(selectedBank_.isEmpty() ? juce::String("NO BANK") : selectedBank_,
                          selectedBank_.isEmpty() ? kDim : kAmber);
    bankField_.setTooltip(isFactory(selectedBank_) ? "Factory bank (read-only)" : "Bank (choosing one loads nothing)");
    categoryField_.setDisplay(category_ ? categoryName(*category_) : juce::String("ALL CATEGORIES"),
                              category_ ? kAmber : kDim);
    tagField_.setDisplay(tag_.isNotEmpty() ? tag_ : juce::String("ANY TAG"), tag_.isNotEmpty() ? kAmber : kDim);

    const bool showMessage = messageUntil_ != 0 && juce::Time::getMillisecondCounter() < messageUntil_;
    if (!showMessage && messageUntil_ != 0)
        messageUntil_ = 0; // message() keeps the text; only the display times out
    const auto active = activePresetName();
    if (showMessage)
        presetField_.setDisplay(message_, messageIsHint_ ? kGreen : kWarn);
    else if (bankError_.isNotEmpty())
        presetField_.setDisplay(bankError_, kWarn);
    else if (active.isNotEmpty())
        presetField_.setDisplay(proc_.hasUnsavedChanges() ? active + " *" : active, kAmber);
    else
        presetField_.setDisplay("NO PRESET", kDim);
    presetField_.setTooltip(showMessage ? message_
                                        : bankError_.isNotEmpty() ? bankError_
                                                                  : juce::String("Load preset (* = unsaved changes)"));

    const bool normal = mode_ == Mode::Normal;
    for (juce::Component* c : {static_cast<juce::Component*>(&prev_), static_cast<juce::Component*>(&presetField_),
                               static_cast<juce::Component*>(&next_), static_cast<juce::Component*>(&save_),
                               static_cast<juce::Component*>(&saveAs_), static_cast<juce::Component*>(&more_)})
        c->setVisible(normal);
    confirmText_.setVisible(!normal);
    confirmDiscard_.setVisible(!normal);
    confirmCancel_.setVisible(!normal);
    confirmSave_.setVisible(mode_ == Mode::ConfirmLoad);
    if (mode_ == Mode::ConfirmLoad)
    {
        confirmText_.setText("UNSAVED CHANGES:", juce::dontSendNotification);
        confirmDiscard_.setButtonText("DISCARD");
    }
    else if (mode_ == Mode::ConfirmDelete)
    {
        confirmText_.setText("DELETE " + deleteTarget_.toUpperCase() + "?", juce::dontSendNotification);
        confirmDiscard_.setButtonText("DELETE");
    }
    if (!normal)
        resized();
}

void PresetBar::resized()
{
    auto area = getLocalBounds();
    const int h = area.getHeight();
    const int gap = std::max(2, h / 6);
    const int arrowW = h;
    const int saveW = juce::roundToInt(h * 2.4f);
    const int saveAsW = juce::roundToInt(h * 3.3f);
    const int moreW = juce::roundToInt(h * 1.3f);
    const int fixed = 2 * arrowW + saveW + saveAsW + moreW + 8 * gap;
    // Field widths by weight: bank, category, tag, search, preset.
    constexpr float kWeights[] = {1.1f, 1.0f, 0.8f, 1.0f, 2.0f};
    constexpr float kTotal = 1.1f + 1.0f + 0.8f + 1.0f + 2.0f;
    const float unit = std::max(0.0f, static_cast<float>(area.getWidth() - fixed)) / kTotal;
    const auto take = [&area](int w) { return area.removeFromLeft(std::clamp(w, 0, std::max(0, area.getWidth()))); };
    const auto skip = [&area, gap] { area.removeFromLeft(std::min(gap, std::max(0, area.getWidth()))); };

    bankField_.setBounds(take(juce::roundToInt(unit * kWeights[0])));
    skip();
    categoryField_.setBounds(take(juce::roundToInt(unit * kWeights[1])));
    skip();
    tagField_.setBounds(take(juce::roundToInt(unit * kWeights[2])));
    skip();
    searchEditor_.setBounds(take(juce::roundToInt(unit * kWeights[3])));
    searchEditor_.applyFontToAllText(mono(fontFor(h)));
    skip();

    // The rest: prev, PRESET, next, SAVE, SAVE AS, "..." or, in its place, the question.
    const auto rest = area;
    prev_.setBounds(take(arrowW));
    skip();
    presetField_.setBounds(take(juce::roundToInt(unit * kWeights[4])));
    skip();
    next_.setBounds(take(arrowW));
    skip();
    save_.setBounds(take(saveW));
    skip();
    saveAs_.setBounds(take(saveAsW));
    skip();
    more_.setBounds(take(moreW));

    auto question = rest;
    const auto right = [&question](int w) { return question.removeFromRight(std::clamp(w, 0, std::max(0, question.getWidth()))); };
    confirmCancel_.setBounds(right(juce::roundToInt(h * 3.4f)));
    right(gap);
    confirmDiscard_.setBounds(right(juce::roundToInt(h * 3.4f)));
    right(gap);
    if (mode_ == Mode::ConfirmLoad)
    {
        confirmSave_.setBounds(right(saveW));
        right(gap);
    }
    confirmText_.setFont(mono(fontFor(h)));
    confirmText_.setBounds(question);
}

} // namespace dd::ui
