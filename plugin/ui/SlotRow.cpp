#include "plugin/ui/SlotRow.h"
#include <array>
#include <cmath>
#include "plugin/ParameterLayout.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {

constexpr int kNumSources = static_cast<int>(Source::Count);

// Display names, in the order of enum Source.
constexpr std::array<const char*, kNumSources> kSourceNames = {
    "None",    "LFO 1",   "LFO 2",     "LFO 3",     "LFO 4",    "Drift 1",   "Drift 2", "Drift 3", "Drift 4",
    "Random 1", "Random 2", "Envelope", "Note",      "Velocity", "Rel Vel",   "Aftertouch", "Mod Wheel", "Pitch Bend",
    "CC 1",    "CC 2",    "CC 3",      "CC 4",      "CC 5",     "CC 6",      "CC 7",    "CC 8",
};

juce::String percentText(double v)
{
    const int p = juce::roundToInt(v * 100.0);
    return (p > 0 ? "+" : "") + juce::String(p) + "%";
}

void styleCombo(juce::ComboBox& c)
{
    c.setColour(juce::ComboBox::backgroundColourId, panel::kLcd);
    c.setColour(juce::ComboBox::textColourId, panel::kAmber);
    c.setColour(juce::ComboBox::outlineColourId, panel::kEdge);
    c.setColour(juce::ComboBox::arrowColourId, panel::kDim);
}

void fillSources(juce::ComboBox& c)
{
    for (int i = 0; i < kNumSources; ++i)
        c.addItem(SlotRow::sourceName(static_cast<Source>(i)), i + 1);
}

} // namespace

const char* SlotRow::sourceName(Source s)
{
    const int i = static_cast<int>(s);
    return i >= 0 && i < kNumSources ? kSourceNames[static_cast<std::size_t>(i)] : "None";
}

bool SlotRow::isUsed(const ModSlot& s)
{
    return s.source != Source::None && static_cast<int>(s.source) < kNumSources && static_cast<int>(s.target) >= 0
        && static_cast<int>(s.target) < static_cast<int>(Target::Count);
}

juce::PopupMenu SlotRow::buildDestinationMenu(Target current)
{
    juce::PopupMenu menu;
    menu.addItem(kNoneId, "None", true, static_cast<int>(current) < 0 || current == Target::Count);
    menu.addSeparator();
    for (int g = 0; g < kNumTargetGroups; ++g)
    {
        juce::PopupMenu sub;
        for (int t = 0; t < static_cast<int>(Target::Count); ++t)
            if (targetGroup(static_cast<Target>(t)) == g)
                sub.addItem(kFirstTargetId + t, targetName(static_cast<Target>(t)), true, static_cast<int>(current) == t);
        menu.addSubMenu(targetGroupName(g), sub, true, nullptr, false, 0);
    }
    return menu;
}

SlotRow::SlotRow(juce::AudioProcessorValueTreeState& apvts, int slot) : slot_(slot)
{
    number_.setButtonText(juce::String(slot + 1));
    number_.setClickingTogglesState(true);
    number_.setTooltip("Click: slot on/off. Double click: clear the row");
    number_.onClick = [this] { emitChanged(); };
    number_.addMouseListener(this, false); // double click on the number clears the row
    addAndMakeVisible(number_);

    fillSources(source_);
    styleCombo(source_);
    source_.setTooltip("Source");
    source_.onChange = [this] { emitChanged(); };
    addAndMakeVisible(source_);

    amount_.setSliderStyle(juce::Slider::LinearHorizontal);
    amount_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 46, 16);
    amount_.setRange(-1.0, 1.0, 0.01);
    amount_.setDoubleClickReturnValue(true, 0.0);
    amount_.setColour(juce::Slider::trackColourId, panel::kAccent);
    amount_.setColour(juce::Slider::backgroundColourId, panel::kEdge);
    amount_.setColour(juce::Slider::thumbColourId, panel::kText);
    amount_.getProperties().set(PanelLook::kBipolar, true);
    amount_.setTooltip("Amount");
    if (slot < kNumAutomatableSlots)
        attachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, slotAmountId(slot), amount_);
    amount_.textFromValueFunction = [](double v) { return percentText(v); };
    amount_.valueFromTextFunction = [](const juce::String& t) {
        return juce::jlimit(-1.0, 1.0, t.retainCharacters("0123456789.-").getDoubleValue() / 100.0);
    };
    amount_.updateText();
    if (slot >= kNumAutomatableSlots)
        amount_.onValueChange = [this] {
            if (!refreshing_)
                emitChanged();
        };
    addAndMakeVisible(amount_);

    destination_.setTooltip("Destination");
    destination_.setColour(juce::TextButton::buttonColourId, panel::kLcd);
    destination_.setColour(juce::TextButton::textColourOffId, panel::kAmber);
    destination_.onClick = [this] { showDestinationMenu(); };
    updateDestinationText();
    addAndMakeVisible(destination_);

    fillSources(amountMod_);
    styleCombo(amountMod_);
    amountMod_.setTooltip("Amount mod: scales the amount with a second source");
    amountMod_.onChange = [this] { emitChanged(); };
    addAndMakeVisible(amountMod_);

    polarity_.setClickingTogglesState(true);
    polarity_.setTooltip("Source polarity: unipolar or bipolar");
    polarity_.onClick = [this] {
        updatePolarityText();
        emitChanged();
    };
    updatePolarityText();
    addAndMakeVisible(polarity_);
}

SlotRow::~SlotRow()
{
    attachment_.reset();
    amount_.textFromValueFunction = nullptr;
    amount_.valueFromTextFunction = nullptr;
}

ModSlot SlotRow::value() const
{
    ModSlot s;
    s.on = number_.getToggleState();
    s.source = static_cast<Source>(juce::jmax(1, source_.getSelectedId()) - 1);
    s.target = target_;
    s.amount = static_cast<float>(amount_.getValue());
    s.amountMod = static_cast<Source>(juce::jmax(1, amountMod_.getSelectedId()) - 1);
    s.bipolarSource = polarity_.getToggleState();
    return s;
}

void SlotRow::setValue(const ModSlot& s)
{
    const juce::ScopedValueSetter<bool> guard(refreshing_, true);
    number_.setToggleState(s.on, juce::dontSendNotification);
    source_.setSelectedId(static_cast<int>(s.source) + 1, juce::dontSendNotification);
    amountMod_.setSelectedId(static_cast<int>(s.amountMod) + 1, juce::dontSendNotification);
    polarity_.setToggleState(s.bipolarSource, juce::dontSendNotification);
    updatePolarityText();
    target_ = s.target;
    updateDestinationText();
    if (slot_ >= kNumAutomatableSlots)
        amount_.setValue(static_cast<double>(s.amount), juce::dontSendNotification);
    used_ = isUsed(value());
    repaint();
}

void SlotRow::setDimmed(bool dimmed)
{
    if (dimmed_ == dimmed)
        return;
    dimmed_ = dimmed;
    setAlpha(dimmed ? 0.45f : 1.0f);
}

void SlotRow::emitChanged()
{
    if (refreshing_)
        return;
    ModSlot m = value();
    const bool nowUsed = isUsed(m);
    if (nowUsed && !used_)
    {
        m.on = true; // a slot that becomes complete starts working
        number_.setToggleState(true, juce::dontSendNotification);
    }
    used_ = nowUsed;
    updateDestinationText();
    if (onChanged)
        onChanged(slot_, m);
}

void SlotRow::chooseDestination(Target t)
{
    target_ = (static_cast<int>(t) >= 0 && static_cast<int>(t) < static_cast<int>(Target::Count)) ? t : Target::Count;
    updateDestinationText();
    emitChanged();
}

void SlotRow::doubleClicked()
{
    {
        const juce::ScopedValueSetter<bool> guard(refreshing_, true);
        number_.setToggleState(false, juce::dontSendNotification);
        source_.setSelectedId(static_cast<int>(Source::None) + 1, juce::dontSendNotification);
        amountMod_.setSelectedId(static_cast<int>(Source::None) + 1, juce::dontSendNotification);
        polarity_.setToggleState(false, juce::dontSendNotification);
        updatePolarityText();
        target_ = Target::Count;
        updateDestinationText();
        amount_.setValue(0.0, slot_ < kNumAutomatableSlots ? juce::sendNotificationSync : juce::dontSendNotification);
    }
    used_ = false;
    if (onChanged)
        onChanged(slot_, ModSlot{});
}

void SlotRow::showDestinationMenu()
{
    auto menu = buildDestinationMenu(target_);
    juce::Component::SafePointer<SlotRow> self(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&destination_), [self](int id) {
        if (self == nullptr || id == 0)
            return;
        self->chooseDestination(id == kNoneId ? Target::Count : static_cast<Target>(id - kFirstTargetId));
    });
}

void SlotRow::updateDestinationText()
{
    destination_.setButtonText(static_cast<int>(target_) < static_cast<int>(Target::Count) ? juce::String(targetName(target_))
                                                                                          : juce::String("-"));
}

void SlotRow::updatePolarityText() { polarity_.setButtonText(polarity_.getToggleState() ? "BI" : "UNI"); }

void SlotRow::resized()
{
    constexpr int gap = 4;
    constexpr int numberW = 28, sourceW = 96, destW = 160, modW = 96, polarityW = 38;
    auto r = getLocalBounds().reduced(0, 1);
    const int amountW = juce::jmax(100, r.getWidth() - (numberW + sourceW + destW + modW + polarityW + 5 * gap));
    auto next = [&](int w) {
        auto c = r.removeFromLeft(w);
        r.removeFromLeft(gap);
        return c;
    };
    number_.setBounds(next(numberW));
    source_.setBounds(next(sourceW));
    amount_.setBounds(next(amountW));
    destination_.setBounds(next(destW));
    amountMod_.setBounds(next(modW));
    polarity_.setBounds(next(polarityW));
}

void SlotRow::paint(juce::Graphics& g)
{
    g.setColour(number_.getToggleState() ? panel::kStrip.brighter(0.05f) : panel::kStrip);
    g.fillRect(getLocalBounds());
}

} // namespace dd::ui
