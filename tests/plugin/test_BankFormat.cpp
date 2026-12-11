// BankFormat: Preset-JSON, Härtung gegen feindliche Dateien, Namen, Fingerprint.
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <juce_core/juce_core.h>
#include "plugin/PluginState.h"
#include "plugin/presets/BankFormat.h"
#include "tests/plugin/BankTestUtil.h"

using namespace dd;
using ddtest::makePreset;

namespace {

double paramOf(const Preset& p, const char* id) { return static_cast<double>(p.parameters[juce::Identifier(id)]); }

// bank.json mit einem Preset, dessen "state" (JSON-Text) frei vorgegeben ist.
juce::String bankWithState(const juce::String& stateJson)
{
    return "{\"version\":1,\"presets\":[{\"name\":\"H\",\"state\":" + stateJson + "}]}";
}

} // namespace

TEST_CASE("preset round trips exactly with 17 digit doubles", "[bank][format]")
{
    Bank bank;
    bank.presets.push_back(makePreset("First"));
    auto second = makePreset("Second", 0.012345678901234568);
    second.parameters = parametersWith(second.parameters, "dd.output.volume", 1.0 / 3.0);
    second.parameters = parametersWith(second.parameters, "dd.lfo1.rate", 0.1 + 0.2);
    second.parameters = parametersWith(second.parameters, "dd.texture.mix", 691.0 / 700.0);
    second.state.slots[3] = { true, Source::Cc1, Target::Osc1Level, 0.1f, Source::None, false };
    second.state.seed = 0xFFFFFFFFu;
    bank.presets.push_back(second);

    const auto json = bankToJson(bank);
    const auto r = bankFromJson(json);
    REQUIRE(r.bank.has_value());
    CHECK_FALSE(r.tooNew);
    CHECK(r.skipped == 0);
    REQUIRE(r.bank->presets.size() == 2);
    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto& a = bank.presets[i];
        const auto& b = r.bank->presets[i];
        CHECK(a.name == b.name);
        CHECK(a.category == b.category);
        CHECK(a.tags == b.tags);
        CHECK(a.author == b.author);
        CHECK(a.description == b.description);
        CHECK(a.nksPages == b.nksPages);
        CHECK(a.state == b.state);
        CHECK(presetFingerprint(a) == presetFingerprint(b));
    }
    const auto& back = r.bank->presets[1];
    CHECK(paramOf(back, "dd.filter.cutoff") == 0.012345678901234568);
    CHECK(paramOf(back, "dd.reverb.mix") == 0.30000000000000004);
    CHECK(paramOf(back, "dd.output.volume") == 1.0 / 3.0);
    CHECK(paramOf(back, "dd.lfo1.rate") == 0.1 + 0.2);
    CHECK(paramOf(back, "dd.texture.mix") == 691.0 / 700.0);
    CHECK(paramOf(back, "dd.mod.slot1.amount") == 2.0 / 3.0);
    CHECK(back.parameters["dd.delay.sync"].isBool());
    CHECK(static_cast<bool>(back.parameters["dd.delay.sync"]));
    CHECK(back.state.slots[3].amount == 0.1f);
    CHECK(back.state.seed == 0xFFFFFFFFu);

    // Schreiben ist deterministisch: ein zweiter Durchlauf ergibt denselben Text.
    CHECK(bankToJson(*r.bank) == json);
}

TEST_CASE("bank json carries version, schema and the nested state", "[bank][format]")
{
    CHECK(kBankVersion == 1);
    Bank b;
    b.presets.push_back(makePreset("A"));
    const auto v = juce::JSON::parse(bankToJson(b));
    REQUIRE(v.isObject());
    CHECK(static_cast<int>(v["version"]) == 1);
    CHECK_FALSE(v.getDynamicObject()->hasProperty("readOnly"));
    REQUIRE(v["presets"].isArray());
    const auto p = v["presets"][0];
    CHECK(p["name"].toString() == "A");
    CHECK(p["category"].toString() == "dub-atmospheres");
    CHECK(p["tags"].size() == 2);
    CHECK(p["parameters"].isObject());
    CHECK(p["nksPages"].size() == 2);
    CHECK(p["state"]["type"].toString() == "DubgedriftedState");
    CHECK(p["state"]["children"].isArray());
    CHECK(p["state"]["props"].isObject());

    b.readOnly = true;
    const auto ro = bankFromJson(bankToJson(b));
    REQUIRE(ro.bank.has_value());
    CHECK(ro.bank->readOnly);
    CHECK_FALSE(bankFromJson(bankToJson({})).bank->readOnly);
}

TEST_CASE("truncated json counts as damaged", "[bank][format][hardening]")
{
    Bank bank;
    bank.presets.push_back(makePreset("A"));
    const auto json = bankToJson(bank);
    for (int cut : { 0, 1, 10, json.length() / 3, json.length() / 2, json.length() - 3, json.length() - 1 })
    {
        INFO("cut at " << cut);
        const auto r = bankFromJson(json.substring(0, cut));
        CHECK_FALSE(r.bank.has_value());
        CHECK_FALSE(r.tooNew);
    }
    CHECK_FALSE(bankFromJson("not json at all").bank.has_value());
    CHECK_FALSE(bankFromJson("[1,2,3]").bank.has_value());
    CHECK_FALSE(bankFromJson("{\"version\": 1}").bank.has_value());
    CHECK_FALSE(bankFromJson("{\"version\": 1, \"presets\": 5}").bank.has_value());
    CHECK_FALSE(bankFromJson("{\"presets\": []}").bank.has_value());
    CHECK_FALSE(bankFromJson("{\"version\": 0, \"presets\": []}").bank.has_value());
    CHECK(bankFromJson("{\"version\": 1, \"presets\": []}").bank.has_value());
}

TEST_CASE("json deeper than 64 levels counts as damaged", "[bank][format][hardening]")
{
    // Der JSON-Parser rekursiert pro Ebene: das darf ihn nicht erreichen.
    const auto deep = juce::String::repeatedString("[", 100000);
    const auto r = bankFromJson(deep);
    CHECK_FALSE(r.bank.has_value());
    CHECK_FALSE(r.tooNew);
    const auto deepInside = "{\"version\": 1, \"presets\": [], \"x\": " + juce::String::repeatedString("{\"a\":", 100000) + "}";
    CHECK_FALSE(bankFromJson(deepInside).bank.has_value());
    const auto justOver = "{\"version\": 1, \"presets\": [], \"x\": " + juce::String::repeatedString("[", kMaxJsonDepth)
                          + juce::String::repeatedString("]", kMaxJsonDepth) + "}";
    CHECK_FALSE(bankFromJson(justOver).bank.has_value());

    // An der Grenze; Klammern in Zeichenketten (auch nach maskiertem Anführungszeichen) zählen nicht.
    const auto atLimit = "{\"version\": 1, \"presets\": [], \"x\": " + juce::String::repeatedString("[", kMaxJsonDepth - 1)
                         + juce::String::repeatedString("]", kMaxJsonDepth - 1) + "}";
    CHECK(bankFromJson(atLimit).bank.has_value());
    const auto inString = "{\"version\": 1, \"presets\": [{\"name\": \"\\\"" + juce::String::repeatedString("[", 1000) + "\"}]}";
    const auto parsed = bankFromJson(inString);
    REQUIRE(parsed.bank.has_value());
    CHECK(parsed.bank->presets.size() == 1);

    // Ein tief verschachtelter "state" innerhalb der Grenze wird vom Zustandsleser begrenzt.
    juce::String nested = "{\"type\":\"DubgedriftedState\",\"children\":[";
    for (int i = 0; i < 25; ++i)
        nested << "{\"type\":\"X\",\"children\":[";
    nested << juce::String::repeatedString("]}", 25) << "]}";
    CHECK(bankFromJson(bankWithState(nested)).bank.has_value());
}

TEST_CASE("a newer version is flagged tooNew", "[bank][format]")
{
    const auto r = bankFromJson("{\"version\": 2, \"presets\": []}");
    CHECK_FALSE(r.bank.has_value());
    CHECK(r.tooNew);
}

TEST_CASE("numbers out of range are clamped", "[bank][format][hardening]")
{
    const auto json = juce::String(
        "{\"version\":1,\"presets\":[{\"name\":\"P\","
        "\"parameters\":{\"big\":1e300,\"small\":-1e300,\"ok\":0.5,\"flag\":true,\"text\":\"x\",\"nothing\":null,"
        "\"list\":[1,2]},"
        "\"state\":{\"type\":\"DubgedriftedState\",\"props\":{\"seed\":1e30},\"children\":["
        "{\"type\":\"Slot\",\"props\":{\"index\":0,\"amount\":1e30,\"source\":1e30,\"target\":-1e30}},"
        "{\"type\":\"Slot\",\"props\":{\"index\":1,\"amount\":-1e30}},"
        "{\"type\":\"Slot\",\"props\":{\"index\":1e30,\"amount\":1}},"
        "{\"type\":\"Midi\",\"props\":{\"cc1\":1e30,\"cc2\":-1e30}}]}}]}");
    const auto r = bankFromJson(json);
    REQUIRE(r.bank.has_value());
    REQUIRE(r.bank->presets.size() == 1);
    const auto& p = r.bank->presets[0];
    CHECK(paramOf(p, "big") == kMaxParameterMagnitude);
    CHECK(paramOf(p, "small") == -kMaxParameterMagnitude);
    CHECK(paramOf(p, "ok") == 0.5);
    CHECK(static_cast<bool>(p.parameters["flag"]));
    for (const char* dropped : { "text", "nothing", "list"})
        CHECK_FALSE(p.parameters.getDynamicObject()->hasProperty(juce::Identifier(dropped)));
    CHECK(p.state.seed == PluginState {}.seed); // 1e30 ist keine gültige Seed: Standard
    CHECK(p.state.slots[0].amount == 1.0f);
    CHECK(p.state.slots[0].source == Source::None);
    CHECK(p.state.slots[0].target == Target::Count);
    CHECK(p.state.slots[1].amount == -1.0f);
    for (int cc : p.state.ccAssignments)
        CHECK(cc == 0);

    const auto tooNew = bankFromJson("{\"version\":1e30,\"presets\":[]}");
    CHECK(tooNew.tooNew);
    CHECK_FALSE(tooNew.bank.has_value());
    const auto negative = bankFromJson("{\"version\":-1e30,\"presets\":[]}");
    CHECK_FALSE(negative.tooNew);
    CHECK_FALSE(negative.bank.has_value());
}

TEST_CASE("bad entries are skipped and counted, valid ones load", "[bank][format][hardening]")
{
    CHECK(bankFromJson(bankToJson({})).skipped == 0);

    const auto json = juce::String(
        "{\"version\":1,\"presets\":["
        "{\"name\":\"A\"},"                                   // gültig, alles andere Standard
        "5,"                                                  // kein Objekt
        "{\"name\":\"  \"},"                                  // leerer Name
        "{},"                                                 // kein Name
        "{\"name\":7},"                                       // Name ist keine Zeichenkette
        "{\"name\":\"B\",\"state\":5},"                       // Zustand unbrauchbar
        "{\"name\":\"C\",\"state\":{\"type\":\"Nope\"}},"     // falsche Wurzel
        "{\"name\":\"D\",\"state\":{\"type\":\"DubgedriftedState\"}}]}"); // gültig
    const auto r = bankFromJson(json);
    REQUIRE(r.bank.has_value());
    REQUIRE(r.bank->presets.size() == 2);
    CHECK(r.bank->presets[0].name == "A");
    CHECK(r.bank->presets[1].name == "D");
    CHECK(r.skipped == 6);
    CHECK(r.bank->presets[0].state == PluginState {});

    juce::String many = "{\"version\":1,\"presets\":[";
    for (int i = 0; i < kMaxPresetsPerBank + 3; ++i)
        many << (i ? "," : "") << "{\"name\":\"p" << i << "\"}";
    many << "]}";
    const auto over = bankFromJson(many);
    REQUIRE(over.bank.has_value());
    CHECK(static_cast<int>(over.bank->presets.size()) == kMaxPresetsPerBank);
    CHECK(over.skipped == 3);
}

TEST_CASE("unknown category falls back to Experimental", "[bank][format]")
{
    const auto parse = [](const juce::String& category) {
        const auto r = bankFromJson("{\"version\":1,\"presets\":[{\"name\":\"P\",\"category\":" + category + "}]}");
        REQUIRE(r.bank.has_value());
        REQUIRE(r.bank->presets.size() == 1);
        return r.bank->presets[0].category;
    };
    CHECK(parse("\"made-up\"") == Category::Experimental);
    CHECK(parse("\"\"") == Category::Experimental);
    CHECK(parse("42") == Category::Experimental);
    CHECK(parse("null") == Category::Experimental);
    CHECK(parse("[\"drones\"]") == Category::Experimental);
    CHECK(parse("\"Drones\"") == Category::Drones); // Schreibweise egal
    {
        const auto r = bankFromJson("{\"version\":1,\"presets\":[{\"name\":\"P\"}]}"); // fehlt ganz
        CHECK(r.bank->presets[0].category == Category::Experimental);
    }

    // Die JSON-Texte sind stabil (Dateiformat).
    CHECK(juce::String(categoryId(Category::Atmospheres)) == "atmospheres");
    CHECK(juce::String(categoryId(Category::Drones)) == "drones");
    CHECK(juce::String(categoryId(Category::DubAtmospheres)) == "dub-atmospheres");
    CHECK(juce::String(categoryId(Category::ShimmerSpaces)) == "shimmer-spaces");
    CHECK(juce::String(categoryId(Category::RhythmicMotion)) == "rhythmic-motion");
    CHECK(juce::String(categoryId(Category::Experimental)) == "experimental");
    for (int i = 0; i < kNumCategories; ++i)
    {
        const auto c = static_cast<Category>(i);
        CHECK(categoryFromId(categoryId(c)) == c);
        CHECK(categoryName(c).isNotEmpty());
    }
    CHECK(categoryName(Category::DubAtmospheres) == "Dub Atmospheres");

    // Eine ungültige Enum-Zahl im Preset wird beim Speichern zu Experimental.
    Preset p;
    p.category = static_cast<Category>(99);
    CHECK(sanitizePreset(p).category == Category::Experimental);
}

TEST_CASE("tags are trimmed, limited and deduplicated case insensitively", "[bank][format]")
{
    juce::StringArray raw { "  Dark ", "dark", "DARK", "", "   ", "Slow\x01" "Fog", juce::String::repeatedString("x", 40), "Slow" };
    const auto tags = sanitizeTags(raw);
    REQUIRE(tags.size() == 4);
    CHECK(tags[0] == "Dark");
    CHECK(tags[1] == "SlowFog");
    CHECK(tags[2] == juce::String::repeatedString("x", kMaxTagLength));
    CHECK(tags[3] == "Slow");

    juce::StringArray many;
    for (int i = 0; i < 25; ++i)
        many.add("tag" + juce::String(i));
    CHECK(sanitizeTags(many).size() == kMaxTagsPerPreset);
    CHECK(sanitizeTags(many)[0] == "tag0");

    // Auch beim Lesen aus der Datei.
    juce::String json = "{\"version\":1,\"presets\":[{\"name\":\"P\",\"tags\":[\"A\",\"a\",\"B\",5,null";
    for (int i = 0; i < 30; ++i)
        json << ",\"t" << i << "\"";
    json << "]}]}";
    const auto r = bankFromJson(json);
    REQUIRE(r.bank.has_value());
    CHECK(r.bank->presets[0].tags.size() == kMaxTagsPerPreset);
    CHECK(r.bank->presets[0].tags[0] == "A");
    CHECK(r.bank->presets[0].tags[1] == "B");
}

TEST_CASE("metadata is sanitised on load", "[bank][format][hardening]")
{
    const auto r = bankFromJson(
        "{\"version\":1,\"presets\":[{\"name\":\"  P\\u0001x  \",\"author\":\"  Me\\u0007 \","
        "\"description\":\"line1\\nline2\\u0001\"}]}");
    REQUIRE(r.bank.has_value());
    const auto& p = r.bank->presets[0];
    CHECK(p.name == "Px");
    CHECK(p.author == "Me");
    CHECK(p.description == "line1\nline2");

    const auto longName = bankFromJson("{\"version\":1,\"presets\":[{\"name\":\"" + juce::String::repeatedString("n", 100)
                                       + "\",\"author\":\"" + juce::String::repeatedString("a", 500)
                                       + "\",\"description\":\"" + juce::String::repeatedString("d", 5000) + "\"}]}");
    REQUIRE(longName.bank.has_value());
    CHECK(longName.bank->presets[0].name.length() == kMaxPresetNameLength);
    CHECK(longName.bank->presets[0].author.length() == kMaxAuthorLength);
    CHECK(longName.bank->presets[0].description.length() == kMaxDescriptionLength);
}

TEST_CASE("nks pages are stored in pages of 8 and limited", "[bank][format]")
{
    std::vector<juce::String> ten;
    for (int i = 0; i < 10; ++i)
        ten.push_back("dd.p" + juce::String(i));
    Preset p = makePreset("N");
    p.nksPages = { ten, {}, { "dd.a", "", juce::String::repeatedString("x", 200) } };
    const auto clean = sanitizePreset(p);
    REQUIRE(clean.nksPages.size() == 2); // die leere Seite entfällt
    CHECK(clean.nksPages[0].size() == static_cast<std::size_t>(kNksPageSize));
    CHECK(clean.nksPages[1] == std::vector<juce::String> { "dd.a" });

    Bank bank;
    bank.presets.push_back(clean);
    const auto r = bankFromJson(bankToJson(bank));
    REQUIRE(r.bank.has_value());
    CHECK(r.bank->presets[0].nksPages == clean.nksPages);

    juce::String json = "{\"version\":1,\"presets\":[{\"name\":\"P\",\"nksPages\":[";
    for (int i = 0; i < 100; ++i)
        json << (i ? "," : "") << "[\"a" << i << "\",7,null]";
    json << ",\"notAPage\"]}]}";
    const auto many = bankFromJson(json);
    REQUIRE(many.bank.has_value());
    CHECK(static_cast<int>(many.bank->presets[0].nksPages.size()) == kMaxNksPages);
    CHECK(many.bank->presets[0].nksPages[0] == std::vector<juce::String> { "a0" });
}

TEST_CASE("hostile PluginState inside a preset is sanitised", "[bank][format][hardening]")
{
    const auto json = bankWithState(
        "{\"type\":\"DubgedriftedState\",\"props\":{\"version\":1,\"seed\":\"7\",\"randomSeedOnLoad\":true},\"children\":["
        "{\"type\":\"Fx\",\"props\":{\"order\":\"3,3,3,3\",\"bypass1\":1}},"
        "{\"type\":\"Slot\",\"props\":{\"index\":0,\"on\":true,\"source\":9999,\"target\":-5,\"amount\":\"nan\","
        "\"amountMod\":123456,\"bipolar\":1}},"
        "{\"type\":\"Slot\",\"props\":{\"index\":1,\"amount\":1e30}},"
        "{\"type\":\"Slot\",\"props\":{\"index\":2,\"amount\":null,\"source\":\"x\"}},"
        "{\"type\":\"Slot\",\"props\":{\"index\":99,\"amount\":1}},"
        "{\"type\":\"Groups\",\"children\":[{\"type\":\"Group\",\"props\":{\"index\":0,"
        "\"name\":\"  \\u0001This name is way too long for a group  \",\"on\":false}},"
        "{\"type\":\"Group\",\"props\":{\"index\":1,\"name\":\"   \"}}]},"
        "{\"type\":\"Midi\",\"props\":{\"cc1\":1,\"cc2\":74,\"cc3\":74,\"cc4\":500,\"cc5\":-3}},"
        "{\"type\":\"Unknown\",\"props\":{\"x\":[1,2,3]},\"children\":[5,\"a\"]}]}");
    const auto r = bankFromJson(json);
    REQUIRE(r.bank.has_value());
    REQUIRE(r.bank->presets.size() == 1);
    const auto& s = r.bank->presets[0].state;
    CHECK(r.skipped == 0);
    CHECK(s.seed == 7);
    CHECK(s.randomSeedOnLoad);
    CHECK(s.order == defaultFxOrder()); // 3,3,3,3 ist keine Permutation
    CHECK(s.bypass[1]);
    CHECK(s.slots[0].source == Source::None);
    CHECK(s.slots[0].target == Target::Count);
    CHECK(s.slots[0].amount == 0.0f); // NaN
    CHECK(s.slots[0].amountMod == Source::None);
    CHECK(s.slots[1].amount == 1.0f);
    CHECK(s.slots[2].amount == 0.0f);
    CHECK(s.slots[2].source == Source::None);
    CHECK_FALSE(s.groupOn[0]);
    CHECK(s.groupNames[0].length() <= kMaxGroupNameLength);
    CHECK(s.groupNames[0].startsWith("This name"));
    CHECK(s.groupNames[1] == "B"); // leer -> Standard
    CHECK(s.ccAssignments[0] == 0); // CC 1 ist das Mod Wheel
    CHECK(s.ccAssignments[1] == 74);
    CHECK(s.ccAssignments[2] == 0); // doppelt
    CHECK(s.ccAssignments[3] == 0);
    CHECK(s.ccAssignments[4] == 0);
    // Der gelesene Zustand ist ein Fixpunkt von sanitize.
    CHECK(sanitize(s) == s);

    // Ein NaN-Amount, der als Zahl geschrieben wird, kommt als 0 zurück.
    Preset p = makePreset("Nan");
    p.state.slots[15].amount = std::numeric_limits<float>::quiet_NaN();
    p.state.slots[16].amount = std::numeric_limits<float>::infinity();
    Bank bank;
    bank.presets.push_back(p); // bankToJson sanitisiert nicht: das Lesen muss es tun
    const auto back = bankFromJson(bankToJson(bank));
    REQUIRE(back.bank.has_value());
    CHECK(back.bank->presets[0].state.slots[15].amount == 0.0f);
    CHECK(back.bank->presets[0].state.slots[16].amount == 0.0f);

    // Zu viele Knoten, zu tief, fehlerhafte Typnamen: nur das Betroffene entfällt.
    juce::String huge = "{\"type\":\"DubgedriftedState\",\"children\":[";
    for (int i = 0; i < 1000; ++i)
        huge << (i ? "," : "") << "{\"type\":\"Slot\",\"props\":{\"index\":" << (i % 32) << ",\"amount\":0.5}}";
    huge << "]}";
    const auto limited = bankFromJson(bankWithState(huge));
    REQUIRE(limited.bank.has_value());
    CHECK(limited.bank->presets[0].state.slots[0].amount == 0.5f);
    CHECK(bankFromJson(bankWithState("{\"type\":\"\",\"children\":[]}")).skipped == 1);
    CHECK(bankFromJson(bankWithState("{\"type\":\"a b!\",\"children\":[]}")).skipped == 1);
}

TEST_CASE("reserved windows names are rejected", "[bank][format][hardening]")
{
    const juce::StringArray existing { "jump up" };
    for (const juce::String name : { "con", "CON", "com1", "COM9", "lpt3", "nul.txt", "aux", "prn.x", "Con.tar.gz" })
    {
        INFO("name " << name);
        CHECK(bankNameProblem(name, existing).isNotEmpty());
        CHECK_FALSE(isPortableFileName(name));
    }
    for (const juce::String name : { "console", "com", "com0", "com10", "nulls", "ok name" })
    {
        INFO("name " << name);
        CHECK(bankNameProblem(name, existing).isEmpty());
        CHECK(isPortableFileName(name));
    }
    CHECK(bankNameProblem("a:b", existing).isNotEmpty());
    CHECK(bankNameProblem("x.", existing).isNotEmpty());
    CHECK(bankNameProblem("x ", existing).isNotEmpty());
    CHECK(bankNameProblem("  ", existing).isNotEmpty());
    CHECK(bankNameProblem("", existing).isNotEmpty());
    CHECK(bankNameProblem("a|b", existing).isNotEmpty());
    CHECK(bankNameProblem("a\tb", existing).isNotEmpty());
    CHECK(bankNameProblem(juce::String::repeatedString("x", 65), existing).isNotEmpty());
    CHECK(bankNameProblem("JUMP up", existing).isNotEmpty());
    CHECK(bankNameProblem(juce::String::repeatedString("x", 64), existing).isEmpty());
    CHECK_FALSE(isPortableFileName("."));
    CHECK_FALSE(isPortableFileName(".."));
    CHECK_FALSE(isPortableFileName("a/b"));
    CHECK_FALSE(isPortableFileName("a\\b"));
    CHECK_FALSE(isPortableFileName("end."));
}

TEST_CASE("duplicate preset name is rejected case insensitively", "[bank][format]")
{
    Bank bank;
    bank.presets.push_back(makePreset("Deep Fog"));
    CHECK(presetNameProblem("", bank).isNotEmpty());
    CHECK(presetNameProblem("   ", bank).isNotEmpty());
    CHECK(presetNameProblem("\x01\x02", bank).isNotEmpty());
    CHECK(presetNameProblem(juce::String::repeatedString("x", 33), bank).isNotEmpty());
    CHECK(presetNameProblem("DEEP fog", bank).isNotEmpty());
    CHECK(presetNameProblem("  deep fog  ", bank).isNotEmpty());
    CHECK(presetNameProblem(juce::String::repeatedString("x", 32), bank).isEmpty());
    CHECK(presetNameProblem("Deep Fog 2", bank).isEmpty());
}

TEST_CASE("fingerprint ignores author and description but not parameters or seed", "[bank][format][fingerprint]")
{
    const auto a = makePreset("A");
    CHECK(presetFingerprint(a) == presetFingerprint(a));

    // Metadaten zählen nicht.
    auto meta = a;
    meta.name = "Other name";
    meta.category = Category::Drones;
    meta.tags = { "x" };
    meta.author = "Someone else";
    meta.description = "changed";
    meta.nksPages.clear();
    CHECK(presetFingerprint(a) == presetFingerprint(meta));

    // Reihenfolge der Parameter und bool/Zahl-Schreibweise zählen nicht.
    auto reordered = a;
    reordered.parameters = parametersWith({}, "dd.mod.slot1.amount", 2.0 / 3.0);
    reordered.parameters = parametersWith(reordered.parameters, "dd.delay.sync", 1.0);
    reordered.parameters = parametersWith(reordered.parameters, "dd.reverb.mix", 0.30000000000000004);
    reordered.parameters = parametersWith(reordered.parameters, "dd.filter.cutoff", 137.0 / 700.0);
    CHECK(presetFingerprint(a) == presetFingerprint(reordered));

    // Der Amount der Slots 1..8 steht in den Parametern, nicht im Zustand.
    auto staleSlot = a;
    staleSlot.state.slots[0].amount = 0.9f;
    CHECK(presetFingerprint(a) == presetFingerprint(staleSlot));

    // Alles, was klingt, zählt.
    const auto differs = [&](const char* what, auto change) {
        auto b = a;
        change(b);
        INFO(what);
        CHECK(presetFingerprint(a) != presetFingerprint(b));
    };
    differs("parameter value", [](Preset& p) { p.parameters = parametersWith(p.parameters, "dd.filter.cutoff", 0.2); });
    differs("parameter tiny change", [](Preset& p) { p.parameters = parametersWith(p.parameters, "dd.filter.cutoff", 137.0 / 700.0 + 1e-15); });
    differs("parameter bool", [](Preset& p) { p.parameters = parametersWith(p.parameters, "dd.delay.sync", false); });
    differs("new parameter", [](Preset& p) { p.parameters = parametersWith(p.parameters, "dd.output.pan", 0.0); });
    differs("removed parameter", [](Preset& p) { p.parameters = parametersWith(p.parameters, "dd.delay.sync", juce::var()); });
    differs("slot 1 amount parameter", [](Preset& p) { p.parameters = parametersWith(p.parameters, "dd.mod.slot1.amount", 0.5); });
    differs("seed", [](Preset& p) { p.state.seed = 4243; });
    differs("randomSeedOnLoad", [](Preset& p) { p.state.randomSeedOnLoad = false; });
    differs("order", [](Preset& p) { p.state.order = defaultFxOrder(); });
    differs("bypass", [](Preset& p) { p.state.bypass[0] = true; });
    differs("slot source", [](Preset& p) { p.state.slots[9].source = Source::Random2; });
    differs("slot target", [](Preset& p) { p.state.slots[9].target = Target::FilterDrive; });
    differs("slot amount 9..32", [](Preset& p) { p.state.slots[9].amount = 0.34f; });
    differs("slot amountMod", [](Preset& p) { p.state.slots[9].amountMod = Source::Lfo2; });
    differs("slot bipolar", [](Preset& p) { p.state.slots[9].bipolarSource = false; });
    differs("slot on", [](Preset& p) { p.state.slots[9].on = false; });
    differs("slot 1 source", [](Preset& p) { p.state.slots[0].source = Source::Lfo1; });
    differs("group on", [](Preset& p) { p.state.groupOn[0] = false; });
    differs("group name", [](Preset& p) { p.state.groupNames[3] = "Z"; });
    differs("cc assignment", [](Preset& p) { p.state.ccAssignments[1] = 22; });
}

TEST_CASE("parametersWith copies and never mutates the original", "[bank][format]")
{
    const auto original = parametersWith({}, "a", 1.0);
    const auto changed = parametersWith(original, "a", 2.0);
    const auto added = parametersWith(original, "b", true);
    CHECK(static_cast<double>(original["a"]) == 1.0);
    CHECK(static_cast<double>(changed["a"]) == 2.0);
    CHECK_FALSE(original.getDynamicObject()->hasProperty("b"));
    CHECK(added.getDynamicObject()->hasProperty("b"));
    CHECK_FALSE(parametersWith(added, "a", "text").getDynamicObject()->hasProperty("a")); // kein Wert -> entfernt
}
