#include "plugin/presets/BankFormat.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <vector>
#include "plugin/ParameterLayout.h"

namespace dd {

namespace {

juce::String num(double v) { return juce::String(v, 17); }

bool isNumber(const juce::var& v) { return v.isDouble() || v.isInt() || v.isInt64(); }

// v als double auf [lo, hi] geklemmt, bevor irgendein Cast passiert (ein feindliches 1e30 als int
// ist undefiniert); fallback, wenn v keine Zahl ist.
double clampedNumber(const juce::var& v, double lo, double hi, double fallback)
{
    if (!isNumber(v))
        return fallback;
    const auto d = static_cast<double>(v);
    return std::isnan(d) ? fallback : std::clamp(d, lo, hi);
}

int intOf(const juce::var& v, int fallback)
{
    return static_cast<int>(clampedNumber(v, static_cast<double>(INT_MIN), static_cast<double>(INT_MAX), fallback));
}

bool isControl(juce::juce_wchar c) { return c < 32 || c == 127; }

bool isReservedWindowsName(const juce::String& name)
{
    auto stem = name.upToFirstOccurrenceOf(".", false, false).trim().toLowerCase();
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul")
        return true;
    if (stem.length() == 4 && (stem.startsWith("com") || stem.startsWith("lpt")))
        return stem[3] >= '1' && stem[3] <= '9';
    return false;
}

// Wahr, wenn [ und { außerhalb von Zeichenketten tiefer als kMaxJsonDepth verschachtelt sind.
// juce::JSON::parse rekursiert pro Ebene, eine feindliche Datei aus "[[[[..." würde den Stack
// sprengen. Zeichenketten wie im JUCE-Parser: '"' oder '\'' öffnet, ein Backslash maskiert das nächste Zeichen.
bool nestsTooDeep(const juce::String& json)
{
    int depth = 0;
    juce::juce_wchar quote = 0;
    bool escaped = false;
    for (auto p = json.getCharPointer(); !p.isEmpty(); ++p)
    {
        const auto c = *p;
        if (quote != 0)
        {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == quote)
                quote = 0;
        }
        else if (c == '"' || c == '\'')
            quote = c;
        else if ((c == '[' || c == '{') && ++depth > kMaxJsonDepth)
            return true;
        else if (c == ']' || c == '}')
            --depth; // kann bei beschädigten Daten unter 0 gehen, was der Parser ohnehin ablehnt
    }
    return false;
}

// Der kürzeste Text mit höchstens 17 signifikanten Stellen, den juce::JSON exakt als v zurückliest
// (juce::JSON::toString behält nur 15 Nachkommastellen).
juce::String jsonDouble(double v)
{
    if (!std::isfinite(v))
        return "null"; // wie juce::JSON; JSON kennt weder inf noch nan
    juce::String text;
    for (int digits = 15; digits <= 17; ++digits)
    {
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s << std::setprecision(digits) << v;
        text = s.str();
        const auto back = juce::JSON::parse("[" + text + "]");
        if (back.isArray() && back.size() == 1 && static_cast<double>(back[0]) == v)
            break;
    }
    return text;
}

// juce::JSON::toString mit jsonDouble für jeden double, im mehrzeiligen Layout von juce. In einen
// std::string geschrieben (ein juce::String wüchse bei jedem Anhängen um genau die Länge: quadratisch
// bei Bänken mit tausend Presets). compact = alles in einer Zeile (der "state" jedes Presets).
void writeJson(std::string& out, const juce::var& v, int indent, bool compact)
{
    const auto newLine = [&](int level) {
        if (!compact)
            out.append(1, '\n').append(static_cast<std::size_t>(level) * 2, ' ');
    };
    if (v.isDouble())
        out += jsonDouble(static_cast<double>(v)).toStdString();
    else if (const auto* arr = v.getArray())
    {
        if (arr->isEmpty())
        {
            out += "[]";
            return;
        }
        out += '[';
        for (int i = 0; i < arr->size(); ++i)
        {
            newLine(indent + 1);
            writeJson(out, (*arr)[i], indent + 1, compact);
            if (i + 1 < arr->size())
                out += ',';
        }
        newLine(indent);
        out += ']';
    }
    else if (auto* obj = v.getDynamicObject())
    {
        const auto& props = obj->getProperties();
        if (props.isEmpty())
        {
            out += "{}";
            return;
        }
        out += '{';
        for (int i = 0; i < props.size(); ++i)
        {
            newLine(indent + 1);
            out += juce::JSON::toString(juce::var(props.getName(i).toString())).toStdString();
            out += compact ? ":" : ": ";
            writeJson(out, props.getValueAt(i), indent + 1, compact || props.getName(i) == juce::Identifier("state"));
            if (i + 1 < props.size())
                out += ',';
        }
        newLine(indent);
        out += '}';
    }
    else
        out += juce::JSON::toString(v).toStdString(); // Zeichenketten, ints, bools
}

// ---- PluginState als JSON ---------------------------------------------------------------------
// Der Baum von toTree(PluginState) 1:1 als { "type", "props", "children" }. Beim Lesen entsteht
// daraus wieder ein ValueTree, der durch fromTree geht (dort wird alles gesäubert). Hier nur die
// Grenzen gegen feindliche Eingaben: Tiefe, Knotenzahl, Eigenschaften je Knoten, nur skalare Werte.

constexpr int kMaxTreeDepth = 4;
constexpr int kMaxTreeNodes = 256;
constexpr int kMaxTreeProps = 64;
constexpr int kMaxTreeString = 4096;

bool isSimpleIdentifier(const juce::String& s)
{
    return s.isNotEmpty() && s.length() <= 64 && s.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
}

juce::var treeToVar(const juce::ValueTree& t)
{
    auto* props = new juce::DynamicObject();
    for (int i = 0; i < t.getNumProperties(); ++i)
    {
        const auto name = t.getPropertyName(i);
        props->setProperty(name, t[name]);
    }
    juce::Array<juce::var> children;
    for (const auto& c : t)
        children.add(treeToVar(c));
    auto* o = new juce::DynamicObject();
    o->setProperty("type", t.getType().toString());
    o->setProperty("props", juce::var(props));
    o->setProperty("children", children);
    return juce::var(o);
}

std::optional<juce::ValueTree> varToTree(const juce::var& v, int depth, int& nodes)
{
    if (!v.isObject() || depth >= kMaxTreeDepth || ++nodes > kMaxTreeNodes)
        return std::nullopt;
    const auto type = v["type"].toString();
    if (!v["type"].isString() || !isSimpleIdentifier(type))
        return std::nullopt;
    juce::ValueTree t{juce::Identifier(type)};
    if (auto* props = v["props"].getDynamicObject())
    {
        int count = 0;
        for (const auto& p : props->getProperties())
        {
            if (++count > kMaxTreeProps)
                break;
            const auto name = p.name.toString();
            if (!isSimpleIdentifier(name))
                continue;
            const auto& value = p.value;
            if (value.isString())
                t.setProperty(p.name, value.toString().substring(0, kMaxTreeString), nullptr);
            else if (value.isBool() || isNumber(value))
                t.setProperty(p.name, value, nullptr);
            // alles andere (null, Objekte, Arrays) entfällt; fromTree nimmt dafür den Standardwert
        }
    }
    if (auto* children = v["children"].getArray())
        for (const auto& c : *children)
        {
            if (auto child = varToTree(c, depth + 1, nodes))
                t.appendChild(*child, nullptr); // nicht lesbare Kinder entfallen, fromTree ignoriert Fehlendes
        }
    return t;
}

// ---- Parameter, Tags, NKS ---------------------------------------------------------------------

bool isValidParameterId(const juce::String& id)
{
    if (id.isEmpty() || id.length() > kMaxParameterIdLength)
        return false;
    for (auto p = id.getCharPointer(); !p.isEmpty(); ++p)
        if (isControl(*p))
            return false;
    return true;
}

juce::var sanitizeParameters(const juce::var& in)
{
    auto* out = new juce::DynamicObject();
    juce::var result(out);
    auto* src = in.getDynamicObject();
    if (src == nullptr)
        return result;
    int kept = 0;
    for (const auto& p : src->getProperties())
    {
        if (kept >= kMaxParameterEntries)
            break;
        const auto id = p.name.toString();
        if (!isValidParameterId(id))
            continue;
        if (p.value.isBool())
            out->setProperty(p.name, static_cast<bool>(p.value));
        else if (isNumber(p.value))
        {
            const auto d = static_cast<double>(p.value);
            if (!std::isfinite(d))
                continue;
            out->setProperty(p.name, std::clamp(d, -kMaxParameterMagnitude, kMaxParameterMagnitude));
        }
        else
            continue;
        ++kept;
    }
    return result;
}

std::vector<std::vector<juce::String>> sanitizeNksPages(const std::vector<std::vector<juce::String>>& in)
{
    std::vector<std::vector<juce::String>> out;
    for (const auto& page : in)
    {
        if (static_cast<int>(out.size()) >= kMaxNksPages)
            break;
        std::vector<juce::String> clean;
        for (const auto& id : page)
        {
            if (static_cast<int>(clean.size()) >= kNksPageSize)
                break;
            if (isValidParameterId(id))
                clean.push_back(id);
        }
        if (!clean.empty())
            out.push_back(std::move(clean));
    }
    return out;
}

juce::String sanitizeDescription(const juce::String& text)
{
    juce::String out;
    const auto limited = text.substring(0, kMaxDescriptionLength * 2);
    for (auto p = limited.getCharPointer(); !p.isEmpty(); ++p)
        if (const auto c = *p; c == '\n' || !isControl(c))
            out += juce::String::charToString(c);
    return out.trim().substring(0, kMaxDescriptionLength).trim();
}

juce::var parametersToVar(const juce::var& p) { return sanitizeParameters(p); }

juce::var nksToVar(const std::vector<std::vector<juce::String>>& pages)
{
    juce::Array<juce::var> out;
    for (const auto& page : pages)
    {
        juce::Array<juce::var> ids;
        for (const auto& id : page)
            ids.add(id);
        out.add(ids);
    }
    return out;
}

std::vector<std::vector<juce::String>> nksFromVar(const juce::var& v)
{
    std::vector<std::vector<juce::String>> pages;
    auto* arr = v.getArray();
    if (arr == nullptr)
        return pages;
    for (const auto& pv : *arr)
    {
        if (static_cast<int>(pages.size()) >= kMaxNksPages * 2)
            break; // genug gesehen, sanitizeNksPages kürzt auf kMaxNksPages
        std::vector<juce::String> ids;
        if (auto* page = pv.getArray())
            for (const auto& id : *page)
            {
                if (static_cast<int>(ids.size()) >= kNksPageSize * 2)
                    break;
                if (id.isString())
                    ids.push_back(id.toString().substring(0, kMaxParameterIdLength + 1));
            }
        pages.push_back(std::move(ids));
    }
    return pages;
}

juce::var presetToVar(const Preset& p)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("name", p.name);
    o->setProperty("category", categoryId(p.category));
    juce::Array<juce::var> tags;
    for (const auto& t : p.tags)
        tags.add(t);
    o->setProperty("tags", tags);
    o->setProperty("author", p.author);
    o->setProperty("description", p.description);
    o->setProperty("parameters", parametersToVar(p.parameters));
    o->setProperty("nksPages", nksToVar(p.nksPages));
    o->setProperty("state", treeToVar(toTree(p.state)));
    return juce::var(o);
}

// nullopt = Eintrag überspringen (kein Name oder unbrauchbarer Zustand).
std::optional<Preset> presetFromVar(const juce::var& pv)
{
    Preset p;
    p.name = sanitizeName(pv["name"].toString(), kMaxPresetNameLength);
    if (!pv["name"].isString() || p.name.isEmpty())
        return std::nullopt;
    p.category = categoryFromId(pv["category"].isString() ? pv["category"].toString().substring(0, 64) : juce::String());
    if (auto* tags = pv["tags"].getArray())
        for (int i = 0; i < tags->size() && i < kMaxTagsPerPreset * 4; ++i)
            if ((*tags)[i].isString())
                p.tags.add((*tags)[i].toString().substring(0, kMaxTagLength * 4));
    p.author = pv["author"].isString() ? pv["author"].toString().substring(0, kMaxAuthorLength * 4) : juce::String();
    p.description = pv["description"].isString() ? pv["description"].toString() : juce::String();
    p.parameters = pv["parameters"];
    p.nksPages = nksFromVar(pv["nksPages"]);

    const auto& sv = pv["state"];
    if (!sv.isVoid())
    {
        int nodes = 0;
        const auto tree = varToTree(sv, 0, nodes);
        if (!tree)
            return std::nullopt;
        auto state = fromTree(*tree);
        if (!state)
            return std::nullopt;
        p.state = std::move(*state);
    }
    return sanitizePreset(std::move(p));
}

} // namespace

const char* categoryId(Category c)
{
    switch (c)
    {
        case Category::Atmospheres: return "atmospheres";
        case Category::Drones: return "drones";
        case Category::DubAtmospheres: return "dub-atmospheres";
        case Category::ShimmerSpaces: return "shimmer-spaces";
        case Category::RhythmicMotion: return "rhythmic-motion";
        case Category::Experimental: return "experimental";
    }
    return "experimental";
}

juce::String categoryName(Category c)
{
    switch (c)
    {
        case Category::Atmospheres: return "Atmospheres";
        case Category::Drones: return "Drones";
        case Category::DubAtmospheres: return "Dub Atmospheres";
        case Category::ShimmerSpaces: return "Shimmer Spaces";
        case Category::RhythmicMotion: return "Rhythmic Motion";
        case Category::Experimental: return "Experimental";
    }
    return "Experimental";
}

Category categoryFromId(const juce::String& id)
{
    const auto key = id.trim().toLowerCase();
    for (int i = 0; i < kNumCategories; ++i)
        if (key == categoryId(static_cast<Category>(i)))
            return static_cast<Category>(i);
    return Category::Experimental;
}

juce::String sanitizeName(const juce::String& text, int maxLength)
{
    // Linear in der Länge des Eingabetexts und nach höchstens maxLength + 1 übernommenen Zeichen fertig:
    // ein juce::String wüchse bei jedem Anhängen um genau ein Zeichen (quadratisch bei Megabyte-Namen).
    if (maxLength <= 0)
        return {};
    std::vector<juce::juce_wchar> kept;
    for (auto p = text.getCharPointer(); !p.isEmpty(); ++p)
    {
        const auto c = *p;
        if (isControl(c))
            continue;
        if (kept.empty() && juce::CharacterFunctions::isWhitespace(c))
            continue; // führende Leerzeichen entfallen (wie trim)
        kept.push_back(c);
        if (kept.size() > static_cast<std::size_t>(maxLength))
            break; // der Rest wird ohnehin abgeschnitten
    }
    kept.push_back(0);
    return juce::String(juce::CharPointer_UTF32(kept.data())).substring(0, maxLength).trim();
}

juce::StringArray sanitizeTags(const juce::StringArray& tags)
{
    juce::StringArray out;
    for (const auto& raw : tags)
    {
        if (out.size() >= kMaxTagsPerPreset)
            break;
        const auto tag = sanitizeName(raw.substring(0, kMaxTagLength * 4), kMaxTagLength);
        if (tag.isNotEmpty() && !out.contains(tag, true))
            out.add(tag);
    }
    return out;
}

juce::var parametersWith(const juce::var& params, const juce::String& id, const juce::var& value)
{
    auto* out = new juce::DynamicObject();
    juce::var result(out);
    if (auto* src = params.getDynamicObject())
        for (const auto& p : src->getProperties())
            out->setProperty(p.name, p.value);
    if (value.isBool() || isNumber(value))
        out->setProperty(juce::Identifier(id), value);
    else
        out->removeProperty(juce::Identifier(id));
    return result;
}

Preset sanitizePreset(Preset p)
{
    p.name = sanitizeName(p.name, kMaxPresetNameLength);
    if (static_cast<int>(p.category) < 0 || static_cast<int>(p.category) >= kNumCategories)
        p.category = Category::Experimental;
    p.tags = sanitizeTags(p.tags);
    p.author = sanitizeName(p.author, kMaxAuthorLength);
    p.description = sanitizeDescription(p.description);
    p.parameters = sanitizeParameters(p.parameters);
    p.nksPages = sanitizeNksPages(p.nksPages);
    p.state = sanitize(std::move(p.state));
    return p;
}

juce::String presetNameProblem(const juce::String& name, const Bank& bank)
{
    const auto clean = sanitizeName(name, kMaxPresetNameLength + 1); // 33 Zeichen genügen, um "zu lang" zu erkennen
    if (clean.isEmpty())
        return juce::String::fromUTF8("The name must not be empty.");
    if (clean.length() > kMaxPresetNameLength)
        return juce::String::fromUTF8("The name is too long (at most ") + juce::String(kMaxPresetNameLength)
               + " characters).";
    for (auto& p : bank.presets)
        if (p.name.equalsIgnoreCase(clean))
            return juce::String::fromUTF8("A preset with this name already exists.");
    return {};
}

juce::String bankNameProblem(const juce::String& name, const juce::StringArray& existingBanks)
{
    if (name.trim().isEmpty())
        return juce::String::fromUTF8("The name must not be empty.");
    if (name.length() > kMaxBankNameLength)
        return juce::String::fromUTF8("The name is too long (at most ") + juce::String(kMaxBankNameLength)
               + " characters).";
    for (auto p = name.getCharPointer(); !p.isEmpty(); ++p)
        if (isControl(*p) || juce::String("\\/:*?\"<>|").containsChar(*p))
            return juce::String::fromUTF8("The name must not contain any of the characters \\ / : * ? \" < > |");
    if (name.endsWithChar('.') || name.endsWithChar(' '))
        return juce::String::fromUTF8("The name must not end with a dot or a space.");
    if (isReservedWindowsName(name))
        return juce::String::fromUTF8("This name is reserved on Windows.");
    if (name.trim().equalsIgnoreCase(kFactoryBankName))
        return juce::String::fromUTF8("This name is reserved for the factory bank.");
    for (auto& b : existingBanks)
        if (b.equalsIgnoreCase(name))
            return juce::String::fromUTF8("A bank with this name already exists.");
    return {};
}

bool isPortableFileName(const juce::String& name)
{
    if (name.isEmpty() || name.endsWithChar('.') || name.endsWithChar(' ')) // auch "." und ".."
        return false;
    for (auto p = name.getCharPointer(); !p.isEmpty(); ++p)
        if (isControl(*p) || juce::String("\\/:*?\"<>|").containsChar(*p))
            return false;
    return !isReservedWindowsName(name);
}

juce::String bankToJson(const Bank& bank)
{
    juce::Array<juce::var> presets;
    for (auto& p : bank.presets)
        presets.add(presetToVar(p));
    auto* root = new juce::DynamicObject();
    root->setProperty("version", kBankVersion);
    if (bank.readOnly)
        root->setProperty("readOnly", true);
    root->setProperty("presets", presets);
    std::string out;
    writeJson(out, juce::var(root), 0, false);
    return juce::String::fromUTF8(out.c_str(), static_cast<int>(out.size()));
}

BankParseResult bankFromJson(const juce::String& json)
{
    BankParseResult result;
    if (nestsTooDeep(json))
        return result;
    try
    {
        const auto root = juce::JSON::parse(json);
        if (!root.isObject() || !isNumber(root["version"]))
            return result;
        const int version = intOf(root["version"], 0);
        if (version > kBankVersion)
        {
            result.tooNew = true;
            return result;
        }
        auto* arr = root["presets"].getArray();
        if (version < 1 || arr == nullptr)
            return result;

        Bank bank;
        bank.readOnly = root["readOnly"].isBool() && static_cast<bool>(root["readOnly"]);
        int skipped = 0;
        for (int i = 0; i < arr->size(); ++i)
        {
            const auto& pv = (*arr)[i];
            if (static_cast<int>(bank.presets.size()) >= kMaxPresetsPerBank)
            {
                skipped += arr->size() - i; // dieser Eintrag und alle danach
                break;
            }
            if (!pv.isObject())
            {
                ++skipped;
                continue;
            }
            if (auto preset = presetFromVar(pv))
                bank.presets.push_back(std::move(*preset));
            else
                ++skipped;
        }
        result.bank = std::move(bank);
        result.skipped = skipped;
    }
    catch (...)
    {
        result.bank.reset();
        result.skipped = 0;
    }
    return result;
}

juce::String presetFingerprint(const Preset& p)
{
    juce::String out;
    // Parameter, nach ID sortiert (Einfügereihenfolge zählt nicht).
    std::vector<std::pair<juce::String, double>> values;
    if (auto* obj = p.parameters.getDynamicObject())
        for (const auto& e : obj->getProperties())
        {
            if (e.value.isBool())
                values.emplace_back(e.name.toString(), static_cast<bool>(e.value) ? 1.0 : 0.0);
            else if (isNumber(e.value))
                values.emplace_back(e.name.toString(), static_cast<double>(e.value));
        }
    std::sort(values.begin(), values.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [id, v] : values)
        out << "P|" << id << '=' << num(v) << '\n';

    const auto& s = p.state;
    out << "S|" << static_cast<juce::int64>(s.seed) << '|' << (s.randomSeedOnLoad ? 1 : 0) << '\n';
    out << "O";
    for (auto b : s.order)
        out << ',' << static_cast<int>(b);
    out << "\nB";
    for (bool b : s.bypass)
        out << ',' << (b ? 1 : 0);
    out << '\n';
    for (std::size_t i = 0; i < s.slots.size(); ++i)
    {
        const auto& slot = s.slots[i];
        out << "M|" << static_cast<int>(i) << '|' << (slot.on ? 1 : 0) << ',' << static_cast<int>(slot.source) << ','
            << static_cast<int>(slot.target) << ',' << static_cast<int>(slot.amountMod) << ',' << (slot.bipolarSource ? 1 : 0);
        if (i >= static_cast<std::size_t>(kNumAutomatableSlots))
            out << ',' << num(static_cast<double>(slot.amount)); // Slots 1..8: Amount steht in den Parametern
        out << '\n';
    }
    out << "G";
    for (std::size_t g = 0; g < s.groupOn.size(); ++g)
        out << '|' << (s.groupOn[g] ? 1 : 0) << ',' << s.groupNames[g].replace("\\", "\\\\").replace("|", "\\|").replace(",", "\\,");
    out << "\nC";
    for (int cc : s.ccAssignments)
        out << ',' << cc;
    out << '\n';
    return out;
}

} // namespace dd
