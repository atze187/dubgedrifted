#include "plugin/PluginState.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

namespace dd {

namespace {

const juce::Identifier kStateType{"DubgedriftedState"};
const juce::Identifier kVersion{"version"};
const juce::Identifier kSeed{"seed"};
const juce::Identifier kRandomSeedOnLoad{"randomSeedOnLoad"};
const juce::Identifier kFx{"Fx"};
const juce::Identifier kOrder{"order"};
const juce::Identifier kSlot{"Slot"};
const juce::Identifier kIndex{"index"};
const juce::Identifier kOn{"on"};
const juce::Identifier kSource{"source"};
const juce::Identifier kTarget{"target"};
const juce::Identifier kAmount{"amount"};
const juce::Identifier kAmountMod{"amountMod"};
const juce::Identifier kBipolar{"bipolar"};
const juce::Identifier kGroups{"Groups"};
const juce::Identifier kGroup{"Group"};
const juce::Identifier kName{"name"};
const juce::Identifier kMidi{"Midi"};

constexpr int kMaxNameInput = 4096; // längere Eingaben werden vor dem Säubern abgeschnitten

juce::Identifier bypassKey(int block) { return juce::Identifier("bypass" + juce::String(block)); }
juce::Identifier ccKey(int slot) { return juce::Identifier("cc" + juce::String(slot + 1)); }

// Ganzzahl aus einem var: int, int64, bool, ganzzahliger double oder eine Zeichenkette aus Ziffern
// (optional mit Minus). Alles andere ist ungültig.
std::optional<juce::int64> readInt(const juce::var& v)
{
    if (v.isInt() || v.isInt64() || v.isBool())
        return static_cast<juce::int64>(v);
    if (v.isDouble())
    {
        const double d = static_cast<double>(v);
        if (std::isfinite(d) && std::floor(d) == d && std::abs(d) < 9.0e15)
            return static_cast<juce::int64>(d);
        return std::nullopt;
    }
    if (!v.isString())
        return std::nullopt;
    const juce::String s = v.toString().trim();
    const juce::String digits = s.startsWithChar('-') ? s.substring(1) : s;
    if (digits.isEmpty() || digits.length() > 18 || !digits.containsOnly("0123456789"))
        return std::nullopt;
    return s.getLargeIntValue();
}

// Zahl aus einem var; nicht endlich oder unlesbar -> nullopt.
std::optional<double> readDouble(const juce::var& v)
{
    double d = 0.0;
    if (v.isDouble() || v.isInt() || v.isInt64() || v.isBool())
        d = static_cast<double>(v);
    else if (v.isString())
    {
        const std::string s = v.toString().trim().toStdString();
        if (s.empty() || s.size() > 64)
            return std::nullopt;
        char* end = nullptr;
        d = std::strtod(s.c_str(), &end);
        if (end != s.c_str() + s.size())
            return std::nullopt;
    }
    else
        return std::nullopt;
    if (!std::isfinite(d))
        return std::nullopt;
    return d;
}

bool readBool(const juce::ValueTree& t, const juce::Identifier& key, bool fallback)
{
    if (!t.hasProperty(key))
        return fallback;
    const auto i = readInt(t[key]);
    if (i.has_value())
        return *i != 0;
    const juce::String s = t[key].toString().trim();
    if (s.equalsIgnoreCase("true"))
        return true;
    if (s.equalsIgnoreCase("false"))
        return false;
    return fallback;
}

int readInt(const juce::ValueTree& t, const juce::Identifier& key, int fallback)
{
    const auto i = readInt(t[key]);
    if (!i.has_value() || *i < -2147483647LL || *i > 2147483647LL)
        return fallback;
    return static_cast<int>(*i);
}

Source sanitizeSource(Source s)
{
    const int i = static_cast<int>(s);
    return (i >= 0 && i < static_cast<int>(Source::Count)) ? s : Source::None;
}

Target sanitizeTarget(Target t)
{
    const int i = static_cast<int>(t);
    return (i >= 0 && i <= static_cast<int>(Target::Count)) ? t : Target::Count;
}

float sanitizeAmount(float a)
{
    return std::isfinite(a) ? std::clamp(a, -1.0f, 1.0f) : 0.0f;
}

juce::String sanitizeGroupName(const juce::String& raw, int group)
{
    juce::String clean;
    const juce::String limited = raw.substring(0, kMaxNameInput);
    for (auto p = limited.getCharPointer(); !p.isEmpty(); ++p)
    {
        const juce::juce_wchar c = *p;
        if (c >= 0x20 && c != 0x7f)
            clean += juce::String::charToString(c);
    }
    clean = clean.trim().substring(0, kMaxGroupNameLength).trim();
    return clean.isEmpty() ? defaultGroupName(group) : clean;
}

std::optional<FxOrder> parseOrder(const juce::String& text)
{
    juce::StringArray tokens;
    tokens.addTokens(text, ",", "");
    if (tokens.size() != 4)
        return std::nullopt;
    FxOrder order{};
    for (int i = 0; i < 4; ++i)
    {
        const auto v = readInt(juce::var(tokens[i]));
        if (!v.has_value() || *v < 0 || *v > 3)
            return std::nullopt;
        order[static_cast<std::size_t>(i)] = static_cast<FxBlock>(*v);
    }
    if (!isValidFxOrder(order))
        return std::nullopt;
    return order;
}

juce::String orderText(const FxOrder& order)
{
    juce::StringArray parts;
    for (auto b : order)
        parts.add(juce::String(static_cast<int>(b)));
    return parts.joinIntoString(",");
}

void readSlot(const juce::ValueTree& t, ModSlot& slot)
{
    slot.on = readBool(t, kOn, slot.on);
    slot.source = static_cast<Source>(readInt(t, kSource, static_cast<int>(slot.source)));
    slot.target = static_cast<Target>(readInt(t, kTarget, static_cast<int>(slot.target)));
    if (t.hasProperty(kAmount))
        slot.amount = static_cast<float>(readDouble(t[kAmount]).value_or(0.0));
    slot.amountMod = static_cast<Source>(readInt(t, kAmountMod, static_cast<int>(slot.amountMod)));
    slot.bipolarSource = readBool(t, kBipolar, slot.bipolarSource);
    // ungültige Werte (Bereich) räumt sanitize() auf
    if (t.hasProperty(kSource) && !readInt(t[kSource]).has_value())
        slot.source = Source::None;
    if (t.hasProperty(kTarget) && !readInt(t[kTarget]).has_value())
        slot.target = Target::Count;
    if (t.hasProperty(kAmountMod) && !readInt(t[kAmountMod]).has_value())
        slot.amountMod = Source::None;
}

bool sameSlot(const ModSlot& a, const ModSlot& b)
{
    return a.on == b.on && a.source == b.source && a.target == b.target && a.amount == b.amount
        && a.amountMod == b.amountMod && a.bipolarSource == b.bipolarSource;
}

} // namespace

bool PluginState::operator==(const PluginState& o) const
{
    if (seed != o.seed || randomSeedOnLoad != o.randomSeedOnLoad || order != o.order || bypass != o.bypass
        || groupOn != o.groupOn || groupNames != o.groupNames || ccAssignments != o.ccAssignments)
        return false;
    for (std::size_t i = 0; i < slots.size(); ++i)
        if (!sameSlot(slots[i], o.slots[i]))
            return false;
    return true;
}

juce::String defaultGroupName(int group)
{
    return juce::String::charToString(static_cast<juce::juce_wchar>('A' + std::clamp(group, 0, 3)));
}

PluginState sanitize(PluginState s)
{
    if (!isValidFxOrder(s.order))
        s.order = defaultFxOrder();
    for (auto& slot : s.slots)
    {
        slot.source = sanitizeSource(slot.source);
        slot.target = sanitizeTarget(slot.target);
        slot.amountMod = sanitizeSource(slot.amountMod);
        slot.amount = sanitizeAmount(slot.amount);
    }
    for (int g = 0; g < 4; ++g)
        s.groupNames[static_cast<std::size_t>(g)] = sanitizeGroupName(s.groupNames[static_cast<std::size_t>(g)], g);
    for (std::size_t i = 0; i < s.ccAssignments.size(); ++i)
    {
        int& cc = s.ccAssignments[i];
        if (cc < 2 || cc > 127)
            cc = 0;
        for (std::size_t j = 0; j < i && cc != 0; ++j)
            if (s.ccAssignments[j] == cc)
                cc = 0; // doppelt: nur der erste Slot behält den CC
    }
    return s;
}

juce::ValueTree toTree(const PluginState& s)
{
    juce::ValueTree t(kStateType);
    t.setProperty(kVersion, kPluginStateVersion, nullptr);
    t.setProperty(kSeed, static_cast<juce::int64>(s.seed), nullptr);
    t.setProperty(kRandomSeedOnLoad, s.randomSeedOnLoad, nullptr);

    juce::ValueTree fx(kFx);
    fx.setProperty(kOrder, orderText(s.order), nullptr);
    for (int b = 0; b < 4; ++b)
        fx.setProperty(bypassKey(b), s.bypass[static_cast<std::size_t>(b)], nullptr);
    t.appendChild(fx, nullptr);

    for (int i = 0; i < kNumSlots; ++i)
    {
        const ModSlot& slot = s.slots[static_cast<std::size_t>(i)];
        juce::ValueTree c(kSlot);
        c.setProperty(kIndex, i, nullptr);
        c.setProperty(kOn, slot.on, nullptr);
        c.setProperty(kSource, static_cast<int>(slot.source), nullptr);
        c.setProperty(kTarget, static_cast<int>(slot.target), nullptr);
        c.setProperty(kAmount, static_cast<double>(slot.amount), nullptr);
        c.setProperty(kAmountMod, static_cast<int>(slot.amountMod), nullptr);
        c.setProperty(kBipolar, slot.bipolarSource, nullptr);
        t.appendChild(c, nullptr);
    }

    juce::ValueTree groups(kGroups);
    for (int g = 0; g < 4; ++g)
    {
        juce::ValueTree c(kGroup);
        c.setProperty(kIndex, g, nullptr);
        c.setProperty(kName, s.groupNames[static_cast<std::size_t>(g)], nullptr);
        c.setProperty(kOn, s.groupOn[static_cast<std::size_t>(g)], nullptr);
        groups.appendChild(c, nullptr);
    }
    t.appendChild(groups, nullptr);

    juce::ValueTree midi(kMidi);
    for (int i = 0; i < kNumCcAssignments; ++i)
        midi.setProperty(ccKey(i), s.ccAssignments[static_cast<std::size_t>(i)], nullptr);
    t.appendChild(midi, nullptr);
    return t;
}

std::optional<PluginState> fromTree(const juce::ValueTree& t)
{
    if (!t.isValid() || !t.hasType(kStateType))
        return std::nullopt;

    PluginState s;
    // Version: neuere Stände werden tolerant gelesen; die Zahl selbst steuert (noch) nichts.
    if (const auto seed = readInt(t[kSeed]); seed.has_value() && *seed >= 0 && *seed <= 0xFFFFFFFFLL)
        s.seed = static_cast<std::uint32_t>(*seed);
    s.randomSeedOnLoad = readBool(t, kRandomSeedOnLoad, s.randomSeedOnLoad);

    const auto fx = t.getChildWithName(kFx);
    if (fx.isValid())
    {
        if (const auto order = parseOrder(fx[kOrder].toString()))
            s.order = *order;
        for (int b = 0; b < 4; ++b)
            s.bypass[static_cast<std::size_t>(b)] = readBool(fx, bypassKey(b), false);
    }

    for (const auto& c : t)
    {
        if (!c.hasType(kSlot))
            continue;
        const auto index = readInt(c[kIndex]);
        if (!index.has_value() || *index < 0 || *index >= kNumSlots)
            continue;
        readSlot(c, s.slots[static_cast<std::size_t>(*index)]);
    }

    const auto groups = t.getChildWithName(kGroups);
    for (int i = 0; groups.isValid() && i < groups.getNumChildren(); ++i)
    {
        const auto c = groups.getChild(i);
        if (!c.hasType(kGroup))
            continue;
        const auto index = readInt(c[kIndex]);
        if (!index.has_value() || *index < 0 || *index > 3)
            continue;
        const auto gi = static_cast<std::size_t>(*index);
        if (c.hasProperty(kName))
            s.groupNames[gi] = c[kName].toString().substring(0, kMaxNameInput);
        s.groupOn[gi] = readBool(c, kOn, true);
    }

    const auto midi = t.getChildWithName(kMidi);
    if (midi.isValid())
        for (int i = 0; i < kNumCcAssignments; ++i)
            s.ccAssignments[static_cast<std::size_t>(i)] = readInt(midi, ccKey(i), 0);

    return sanitize(std::move(s));
}

void applyPluginState(const PluginState& s, EngineParams& p)
{
    p.seed = s.seed;
    p.order = s.order;
    p.bypass = s.bypass;
    p.slots = s.slots;
    p.groupOn = s.groupOn;
    p.ccAssign = s.ccAssignments;
}

} // namespace dd
