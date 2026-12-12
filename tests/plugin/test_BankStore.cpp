// BankStore: Bankordner, Presets speichern, laden, löschen, Schutz vor Datenverlust.
#include <catch2/catch_test_macros.hpp>
#include <juce_core/juce_core.h>
#include "plugin/presets/BankFormat.h"
#include "plugin/presets/BankStore.h"
#include "tests/plugin/BankTestUtil.h"

using namespace dd;
using ddtest::makePreset;
using Error = BankStore::Error;

namespace {

struct StoreFixture : ddtest::TempDir
{
    BankStore store;
    StoreFixture() : ddtest::TempDir("ddbank"), store(dir.getChildFile("Presets")) {}

    juce::File bankJson(const juce::String& bank) const { return store.bankDir(bank).getChildFile("bank.json"); }

    std::vector<juce::String> presetNames(const juce::String& bank) const
    {
        std::vector<juce::String> names;
        if (auto b = store.readBank(bank).bank)
            for (auto& p : b->presets)
                names.push_back(p.name);
        return names;
    }

    // Eine Bank "B" mit hand geschriebenem bank.json-Text.
    void rawBank(const juce::String& json)
    {
        REQUIRE(store.createBank("B").ok());
        REQUIRE(bankJson("B").replaceWithText(json));
    }
};

} // namespace

TEST_CASE("BankStore: defaultRoot is Documents/Dubgedrifted/Presets", "[bank][store]")
{
    const auto root = BankStore::defaultRoot();
    CHECK(root.getFileName() == "Presets");
    CHECK(root.getParentDirectory().getFileName() == "Dubgedrifted");
    CHECK(root.getParentDirectory().getParentDirectory()
          == juce::File::getSpecialLocation(juce::File::userDocumentsDirectory));
}

TEST_CASE("BankStore: createBank makes a folder with an empty bank.json", "[bank][store]")
{
    StoreFixture f;
    const auto r = f.store.createBank("Dub One");
    REQUIRE(r.ok());
    CHECK(r.error == Error::None);
    CHECK(f.store.bankDir("Dub One") == f.store.root().getChildFile("Dub One"));
    REQUIRE(f.bankJson("Dub One").existsAsFile());
    const auto parsed = f.store.readBank("Dub One");
    REQUIRE(parsed.bank.has_value());
    CHECK(parsed.bank->presets.empty());
    CHECK_FALSE(parsed.bank->readOnly);
    CHECK(f.store.listBanks() == juce::StringArray { "Dub One" });
    // keine Reste neben bank.json, kein samples-Ordner
    CHECK(f.store.bankDir("Dub One").getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1);
}

TEST_CASE("BankStore: createBank rejects a bad or taken name", "[bank][store]")
{
    StoreFixture f;
    REQUIRE(f.store.createBank("Dub").ok());

    auto r = f.store.createBank("a/b");
    CHECK(r.error == Error::InvalidName);
    CHECK(r.message.isNotEmpty());
    CHECK(f.store.createBank("").error == Error::InvalidName);
    CHECK(f.store.createBank("con").error == Error::InvalidName);
    CHECK(f.store.createBank("com1").error == Error::InvalidName);
    CHECK(f.store.createBank("nul.txt").error == Error::InvalidName);

    r = f.store.createBank("dub");
    CHECK(r.error == Error::NameTaken);
    CHECK(r.message.isNotEmpty());

    // Ein Ordner ohne bank.json ist keine Bank, sein Name ist aber vergeben.
    f.store.bankDir("Folder").createDirectory();
    CHECK(f.store.createBank("Folder").error == Error::NameTaken);
    CHECK_FALSE(f.bankJson("Folder").exists());
    CHECK(f.store.listBanks() == juce::StringArray { "Dub" });
}

TEST_CASE("BankStore: listBanks is sorted case insensitively", "[bank][store]")
{
    StoreFixture f;
    for (const char* name : { "beta", "Alpha", "gamma", "Delta" })
        REQUIRE(f.store.createBank(name).ok());
    CHECK(f.store.listBanks() == juce::StringArray { "Alpha", "beta", "Delta", "gamma" });
}

TEST_CASE("BankStore: savePreset then loadPreset gives the same preset", "[bank][store]")
{
    StoreFixture f;
    REQUIRE(f.store.createBank("B").ok());
    const auto a = makePreset("First");
    auto b = makePreset("Second", 0.5);
    b.category = Category::Drones;

    REQUIRE(f.store.savePreset("B", a, false).ok());
    REQUIRE(f.store.savePreset("B", b, false).ok());
    CHECK(f.presetNames("B") == std::vector<juce::String> { "First", "Second" });

    const auto loaded = f.store.loadPreset("B", "first"); // Schreibweise egal
    REQUIRE(loaded.result.ok());
    CHECK(loaded.preset.name == "First");
    CHECK(presetFingerprint(loaded.preset) == presetFingerprint(a));
    CHECK(loaded.preset.state == a.state);
    CHECK(loaded.preset.category == Category::DubAtmospheres);
    CHECK(loaded.preset.tags == a.tags);
    CHECK(loaded.preset.author == a.author);
    CHECK(loaded.preset.nksPages == a.nksPages);
    CHECK(f.store.loadPreset("B", "Second").preset.category == Category::Drones);

    CHECK(f.store.loadPreset("B", "Nope").result.error == Error::PresetMissing);
    CHECK(f.store.loadPreset("Nope", "First").result.error == Error::BankMissing);
    // Kein .tmp bleibt liegen.
    CHECK(f.store.bankDir("B").getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1);
}

TEST_CASE("BankStore: savePreset sanitises what it stores", "[bank][store]")
{
    StoreFixture f;
    REQUIRE(f.store.createBank("B").ok());
    auto p = makePreset("  Messy\x01 ");
    p.tags = { "Dark", "dark", " ", "Slow" };
    p.author = "  Me ";
    p.state.slots[1].amount = 5.0f;
    REQUIRE(f.store.savePreset("B", p, false).ok());
    const auto loaded = f.store.loadPreset("B", "Messy");
    REQUIRE(loaded.result.ok());
    CHECK(loaded.preset.name == "Messy");
    CHECK(loaded.preset.tags == juce::StringArray { "Dark", "Slow" });
    CHECK(loaded.preset.author == "Me");
    CHECK(loaded.preset.state.slots[1].amount == 1.0f);

    for (const auto& bad : juce::StringArray { "", "   ", "\x01", juce::String::repeatedString("x", 33) })
    {
        auto q = makePreset("ok");
        q.name = bad;
        CHECK(f.store.savePreset("B", q, false).error == Error::InvalidName);
    }
    CHECK(f.presetNames("B").size() == 1);
}

TEST_CASE("duplicate preset name is rejected case insensitively in the store", "[bank][store]")
{
    StoreFixture f;
    REQUIRE(f.store.createBank("B").ok());
    REQUIRE(f.store.savePreset("B", makePreset("Deep Fog"), false).ok());
    REQUIRE(f.store.savePreset("B", makePreset("Other"), false).ok());
    const auto before = f.bankJson("B").loadFileAsString();

    const auto r = f.store.savePreset("B", makePreset("deep FOG", 0.9), false);
    CHECK(r.error == Error::NameTaken);
    CHECK(r.message.isNotEmpty());
    CHECK(f.bankJson("B").loadFileAsString() == before);

    // Mit overwrite wird an Ort und Stelle ersetzt, die Reihenfolge bleibt.
    REQUIRE(f.store.savePreset("B", makePreset("deep FOG", 0.9), true).ok());
    CHECK(f.presetNames("B") == std::vector<juce::String> { "deep FOG", "Other" });
    CHECK(static_cast<double>(f.store.loadPreset("B", "Deep Fog").preset.parameters["dd.filter.cutoff"]) == 0.9);
}

TEST_CASE("newer version is refused and not overwritten", "[bank][store][hardening]")
{
    StoreFixture f;
    const juce::String newer = "{\"version\": 99, \"presets\": [{\"name\":\"Future\",\"magic\":42}]}";
    f.rawBank(newer);

    CHECK(f.store.readBank("B").tooNew);
    const auto r = f.store.savePreset("B", makePreset("New"), false);
    CHECK(r.error == Error::BankTooNew);
    CHECK(r.message.isNotEmpty());
    CHECK(f.store.savePreset("B", makePreset("New"), true).error == Error::BankTooNew);
    CHECK(f.store.deletePreset("B", "Future").error == Error::BankTooNew);
    CHECK(f.store.loadPreset("B", "Future").result.error == Error::BankTooNew);
    CHECK(f.bankJson("B").loadFileAsString() == newer);
    CHECK(f.store.bankDir("B").getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1);
}

TEST_CASE("a damaged bank is never overwritten", "[bank][store][hardening]")
{
    StoreFixture f;
    for (const auto& damaged : juce::StringArray { "{ not json", "", juce::String::repeatedString("[", 5000), "{\"version\":1}" })
    {
        f.store.bankDir("B").deleteRecursively();
        f.rawBank(damaged);
        INFO("content " << damaged.substring(0, 20));
        CHECK(f.store.savePreset("B", makePreset("New"), false).error == Error::BankUnreadable);
        CHECK(f.store.deletePreset("B", "New").error == Error::BankUnreadable);
        CHECK(f.store.loadPreset("B", "New").result.error == Error::BankUnreadable);
        CHECK(f.bankJson("B").loadFileAsString() == damaged);
    }
}

TEST_CASE("saving into a bank with unreadable entries is refused", "[bank][store][hardening]")
{
    StoreFixture f;
    const juce::String json = "{\"version\":1,\"presets\":[{\"name\":\"Good\"},5,{\"name\":\"B\",\"state\":7}]}";
    f.rawBank(json);

    const auto parsed = f.store.readBank("B");
    REQUIRE(parsed.bank.has_value());
    CHECK(parsed.skipped == 2);
    CHECK(f.store.loadPreset("B", "Good").result.ok()); // Lesen geht

    const auto r = f.store.savePreset("B", makePreset("New"), false);
    CHECK(r.error == Error::BankHasUnreadableEntries);
    CHECK(r.message.isNotEmpty());
    CHECK(f.store.savePreset("B", makePreset("Good"), true).error == Error::BankHasUnreadableEntries);
    CHECK(f.store.deletePreset("B", "Good").error == Error::BankHasUnreadableEntries);
    CHECK(f.bankJson("B").loadFileAsString() == json);
}

TEST_CASE("read-only bank refuses save", "[bank][store]")
{
    StoreFixture f;
    f.rawBank("{\"version\":1,\"readOnly\":true,\"presets\":[{\"name\":\"Keep\"}]}");
    const auto before = f.bankJson("B").loadFileAsString();

    REQUIRE(f.store.readBank("B").bank.has_value());
    CHECK(f.store.readBank("B").bank->readOnly);
    const auto r = f.store.savePreset("B", makePreset("New"), false);
    CHECK(r.error == Error::ReadOnly);
    CHECK(r.message.isNotEmpty());
    CHECK(f.store.savePreset("B", makePreset("Keep"), true).error == Error::ReadOnly);
    CHECK(f.store.deletePreset("B", "Keep").error == Error::ReadOnly);
    CHECK(f.bankJson("B").loadFileAsString() == before);
    CHECK(f.store.loadPreset("B", "Keep").result.ok());

    // Eine schreibbare Bank daneben bleibt schreibbar.
    REQUIRE(f.store.createBank("Mine").ok());
    CHECK(f.store.savePreset("Mine", makePreset("New"), false).ok());
}

TEST_CASE("factoryBanks parses the embedded text as one read-only bank", "[bank][store]")
{
    CHECK(BankStore::factoryBanks("").empty());
    CHECK(BankStore::factoryBanks("   \n").empty());
    CHECK(BankStore::factoryBanks("{ not json").empty());
    CHECK(BankStore::factoryBanks("{\"version\":99,\"presets\":[]}").empty());

    Bank source;
    source.presets.push_back(makePreset("Frozen Horizon"));
    source.presets.push_back(makePreset("Endless Fog"));
    const auto banks = BankStore::factoryBanks(bankToJson(source)); // readOnly steht nicht im Text
    REQUIRE(banks.size() == 1);
    CHECK(banks[0].readOnly);
    REQUIRE(banks[0].presets.size() == 2);
    CHECK(banks[0].presets[1].name == "Endless Fog");
    CHECK(presetFingerprint(banks[0].presets[0]) == presetFingerprint(source.presets[0]));
    CHECK(juce::String(BankStore::kFactoryBankName) == "Factory");
}

TEST_CASE("BankStore: deletePreset removes one preset", "[bank][store]")
{
    StoreFixture f;
    REQUIRE(f.store.createBank("B").ok());
    for (const char* name : { "One", "Two", "Three" })
        REQUIRE(f.store.savePreset("B", makePreset(name), false).ok());
    CHECK(f.store.deletePreset("B", "two").ok());
    CHECK(f.presetNames("B") == std::vector<juce::String> { "One", "Three" });
    CHECK(f.store.deletePreset("B", "two").error == Error::PresetMissing);
    CHECK(f.store.deletePreset("Nope", "One").error == Error::BankMissing);
    CHECK(f.presetNames("B").size() == 2);
}

TEST_CASE("BankStore: a full bank takes no new preset but allows overwriting", "[bank][store]")
{
    StoreFixture f;
    juce::String json = "{\"version\":1,\"presets\":[";
    for (int i = 0; i < kMaxPresetsPerBank; ++i)
        json << (i ? "," : "") << "{\"name\":\"p" << i << "\"}";
    json << "]}";
    f.rawBank(json);

    CHECK(f.store.savePreset("B", makePreset("one more"), false).error == Error::BankFull);
    CHECK(f.store.savePreset("B", makePreset("p5"), false).error == Error::NameTaken);
    CHECK(f.store.savePreset("B", makePreset("P5"), true).ok());
    CHECK(static_cast<int>(f.presetNames("B").size()) == kMaxPresetsPerBank);
    CHECK(f.store.deletePreset("B", "p0").ok());
    CHECK(f.store.savePreset("B", makePreset("one more"), false).ok());
}

TEST_CASE("BankStore: bank names with path parts or the factory name touch no file", "[bank][store][hardening]")
{
    StoreFixture f;
    REQUIRE(f.store.createBank("Mine").ok());
    // Eine gültige Bank NEBEN dem Wurzelordner und ein von Hand angelegter Ordner "Factory" darin.
    const auto outside = f.dir.getChildFile("Outside");
    REQUIRE(outside.createDirectory().wasOk());
    REQUIRE(outside.getChildFile("bank.json").replaceWithText(bankToJson({})));
    const auto handMade = f.store.root().getChildFile("Factory");
    REQUIRE(handMade.createDirectory().wasOk());
    REQUIRE(handMade.getChildFile("bank.json").replaceWithText(bankToJson({})));
    const auto outsideBefore = outside.getChildFile("bank.json").loadFileAsString();
    const auto handMadeBefore = handMade.getChildFile("bank.json").loadFileAsString();

    for (const char* bad : {"..", ".", "../Outside", "..\\Outside", "Mine/..", "Factory", "factory", "FACTORY", ""})
    {
        INFO("'" << bad << "'");
        CHECK_FALSE(BankStore::isUsableBankName(bad));
        CHECK(f.store.bankDir(bad) == juce::File());
        CHECK_FALSE(f.store.readBank(bad).bank.has_value());
        CHECK(f.store.loadPreset(bad, "X").result.error == Error::InvalidName);
        CHECK(f.store.savePreset(bad, makePreset("X"), true).error == Error::InvalidName);
        CHECK(f.store.deletePreset(bad, "X").error == Error::InvalidName);
        CHECK(f.store.createBank(bad).error == Error::InvalidName);
        CHECK(f.store.checkBank(bad, {}).error == Error::InvalidName);
    }
    CHECK(outside.getChildFile("bank.json").loadFileAsString() == outsideBefore);
    CHECK(handMade.getChildFile("bank.json").loadFileAsString() == handMadeBefore);
    // Der Ordner "Factory" wird nicht gelistet (der Name gehört der Werksbank).
    CHECK(f.store.listBanks() == juce::StringArray {"Mine"});
    CHECK(BankStore::isUsableBankName("Mine"));
    CHECK(BankStore::isUsableBankName("Factory Extras"));
}

TEST_CASE("BankStore: an oversized bank.json reads as unreadable and is never overwritten", "[bank][store][hardening]")
{
    StoreFixture f;
    REQUIRE(f.store.createBank("Big").ok());
    {
        juce::FileOutputStream out(f.bankJson("Big"));
        REQUIRE(out.openedOk());
        out.setPosition(0);
        out.truncate();
        out << "{\"version\": 1, \"presets\": []}";
        const juce::String pad(juce::String::repeatedString(" ", 1 << 20));
        for (int i = 0; i < 17; ++i)
            out << pad;
    }
    REQUIRE(f.bankJson("Big").getSize() > juce::int64(16) * 1024 * 1024);
    CHECK_FALSE(f.store.readBank("Big").bank.has_value());
    CHECK(f.store.loadPreset("Big", "X").result.error == Error::BankUnreadable);
    CHECK(f.store.savePreset("Big", makePreset("X"), false).error == Error::BankUnreadable);
    CHECK(f.bankJson("Big").getSize() > juce::int64(16) * 1024 * 1024);
}
