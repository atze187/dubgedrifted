// BankArchive: Zip-Export einer Bank und der sichere Import eines Zips von jemand anderem.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <set>
#include <juce_core/juce_core.h>
#include "plugin/presets/BankArchive.h"
#include "plugin/presets/BankFormat.h"
#include "plugin/presets/BankStore.h"
#include "tests/plugin/BankTestUtil.h"

using namespace dd;
using ddtest::makePreset;
using Error = BankStore::Error;

namespace {

struct ArchiveFixture : ddtest::TempDir
{
    BankStore store;
    BankStore other; // der Presetordner eines zweiten Rechners, noch nicht angelegt

    ArchiveFixture() : ddtest::TempDir("ddarchive"), store(dir.getChildFile("Presets")), other(dir.getChildFile("Other")) {}

    // Bank "Dub" mit zwei Presets.
    void makeBank()
    {
        REQUIRE(store.createBank("Dub").ok());
        REQUIRE(store.savePreset("Dub", makePreset("One"), false).ok());
        REQUIRE(store.savePreset("Dub", makePreset("Two", 0.7), false).ok());
    }

    juce::File zip(const juce::String& name) const { return dir.getChildFile(name); }

    // Alles unter `root`, relativ, mit '/'.
    static std::set<juce::String> tree(const juce::File& root)
    {
        std::set<juce::String> out;
        for (auto& f : root.findChildFiles(juce::File::findFilesAndDirectories, true))
            out.insert(f.getRelativePathFrom(root).replaceCharacter('\\', '/'));
        return out;
    }
};

std::set<juce::String> entryNames(const juce::File& zipFile)
{
    juce::ZipFile zip(zipFile);
    std::set<juce::String> names;
    for (int i = 0; i < zip.getNumEntries(); ++i)
        names.insert(zip.getEntry(i)->filename);
    return names;
}

// Ein Zip mit genau diesen Einträgen (Name, Inhalt); Namen werden ungeprüft so gespeichert.
juce::File handZip(const juce::File& file, const std::vector<std::pair<juce::String, juce::String>>& entries)
{
    juce::ZipFile::Builder builder;
    for (auto& [name, content] : entries)
        builder.addEntry(std::make_unique<juce::MemoryInputStream>(content.toRawUTF8(), content.getNumBytesAsUTF8(), true), 0,
                         name, juce::Time::getCurrentTime());
    file.deleteFile();
    juce::FileOutputStream out(file);
    REQUIRE(out.openedOk());
    REQUIRE(builder.writeToStream(out, nullptr));
    return file;
}

// Ändert im Central Directory den Eintrag `entry`: Offset 24 = deklarierte unkomprimierte Größe,
// Offset 38 = externe Attribute (oberes Nibble 0xA = Symlink, wie JUCE sie liest).
void patchCentralDirectory(const juce::File& zipFile, const juce::String& entry, int offset, juce::uint32 value)
{
    juce::MemoryBlock data;
    REQUIRE(zipFile.loadFileAsData(data));
    auto* bytes = static_cast<juce::uint8*>(data.getData());
    bool patched = false;
    for (size_t i = 0; i + 46 <= data.getSize(); ++i)
    {
        if (juce::ByteOrder::littleEndianInt(bytes + i) != 0x02014b50)
            continue;
        const auto nameLen = juce::ByteOrder::littleEndianShort(bytes + i + 28);
        if (juce::String::fromUTF8(reinterpret_cast<const char*>(bytes + i + 46), nameLen) != entry)
            continue;
        for (int b = 0; b < 4; ++b)
            bytes[i + static_cast<size_t>(offset) + static_cast<size_t>(b)] = static_cast<juce::uint8>(value >> (8 * b));
        patched = true;
    }
    REQUIRE(patched);
    REQUIRE(zipFile.replaceWithData(data.getData(), data.getSize()));
}

void patchDeclaredSize(const juce::File& zipFile, const juce::String& entry, juce::uint32 declared)
{
    patchCentralDirectory(zipFile, entry, 24, declared);
}

void patchAsSymlink(const juce::File& zipFile, const juce::String& entry)
{
    patchCentralDirectory(zipFile, entry, 38, 0xA1FF0000u); // Unix-Modus 0120777
}

juce::String emptyBankJson() { return bankToJson({}); }

} // namespace

TEST_CASE("Archive: export packs only bank.json under one top folder", "[bank][archive]")
{
    ArchiveFixture f;
    f.makeBank();
    // Eine fremde Datei im Bankordner kommt nicht mit.
    REQUIRE(f.store.bankDir("Dub").getChildFile("notes.txt").replaceWithText("x"));
    const auto target = f.zip("Dub.zip");

    const auto r = exportBank(f.store, "Dub", target);
    REQUIRE(r.ok());
    CHECK(r.message.isEmpty());
    REQUIRE(target.existsAsFile());
    CHECK(entryNames(target) == std::set<juce::String> { "Dub/bank.json" });
    // Keine temporäre Datei neben dem Zip.
    CHECK(f.dir.getNumberOfChildFiles(juce::File::findFiles) == 1);
}

TEST_CASE("Archive: export of a missing, damaged or too new bank fails and writes no zip", "[bank][archive]")
{
    ArchiveFixture f;
    const auto target = f.zip("Dub.zip");
    CHECK(exportBank(f.store, "Nope", target).error == Error::BankMissing);
    CHECK_FALSE(target.exists());

    REQUIRE(f.store.createBank("Bad").ok());
    REQUIRE(f.store.bankDir("Bad").getChildFile("bank.json").replaceWithText("{ not json"));
    CHECK(exportBank(f.store, "Bad", target).error == Error::BankUnreadable);
    REQUIRE(f.store.createBank("New").ok());
    REQUIRE(f.store.bankDir("New").getChildFile("bank.json").replaceWithText("{\"version\":9,\"presets\":[]}"));
    CHECK(exportBank(f.store, "New", target).error == Error::BankTooNew);
    CHECK_FALSE(target.exists());
    CHECK(f.dir.getNumberOfChildFiles(juce::File::findFiles) == 0);

    SECTION("an existing zip at the target stays as it was")
    {
        REQUIRE(target.replaceWithText("old"));
        CHECK_FALSE(exportBank(f.store, "Bad", target).ok());
        CHECK(target.loadFileAsString() == "old");
    }
}

TEST_CASE("Archive: export refuses a bank folder name that import would reject", "[bank][archive]")
{
    ArchiveFixture f;
    const auto target = f.zip("bad.zip");
    for (const juce::String name : { "a:b", "con", "end.", "x?" })
    {
        INFO("bank " << name);
        const auto r = exportBank(f.store, name, target);
        CHECK(r.error == Error::InvalidName);
        CHECK(r.message == bankNameProblem(name, {}));
        CHECK_FALSE(target.exists());
    }
}

TEST_CASE("zip round trip equals source", "[bank][archive]")
{
    ArchiveFixture f;
    f.makeBank();
    const auto target = f.zip("Dub.zip");
    REQUIRE(exportBank(f.store, "Dub", target).ok());

    juce::String imported;
    const auto r = importBank(f.other, target, imported);
    REQUIRE(r.ok());
    CHECK(imported == "Dub");
    CHECK(f.other.listBanks() == juce::StringArray { "Dub" });
    // Nur der Bankordner, keine Reste.
    CHECK(f.other.root().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1);
    CHECK(ArchiveFixture::tree(f.other.bankDir("Dub")) == std::set<juce::String> { "bank.json" });
    CHECK(f.other.bankDir("Dub").getChildFile("bank.json").loadFileAsString()
          == f.store.bankDir("Dub").getChildFile("bank.json").loadFileAsString());

    const auto original = f.store.readBank("Dub");
    const auto copy = f.other.readBank("Dub");
    REQUIRE(original.bank.has_value());
    REQUIRE(copy.bank.has_value());
    REQUIRE(copy.bank->presets.size() == original.bank->presets.size());
    for (std::size_t i = 0; i < original.bank->presets.size(); ++i)
    {
        CHECK(copy.bank->presets[i].name == original.bank->presets[i].name);
        CHECK(presetFingerprint(copy.bank->presets[i]) == presetFingerprint(original.bank->presets[i]));
        CHECK(copy.bank->presets[i].state == original.bank->presets[i].state);
        CHECK(copy.bank->presets[i].tags == original.bank->presets[i].tags);
    }
    CHECK(f.other.loadPreset("Dub", "Two").result.ok());
}

TEST_CASE("Archive: import into an existing name creates \"Name (2)\" and leaves the original untouched", "[bank][archive]")
{
    ArchiveFixture f;
    f.makeBank();
    const auto target = f.zip("Dub.zip");
    REQUIRE(exportBank(f.store, "Dub", target).ok());
    const auto before = ArchiveFixture::tree(f.store.bankDir("Dub"));
    const auto json = f.store.bankDir("Dub").getChildFile("bank.json").loadFileAsString();

    juce::String imported;
    REQUIRE(importBank(f.store, target, imported).ok());
    CHECK(imported == "Dub (2)");
    REQUIRE(importBank(f.store, target, imported).ok());
    CHECK(imported == "Dub (3)");

    CHECK(f.store.listBanks() == juce::StringArray { "Dub", "Dub (2)", "Dub (3)" });
    CHECK(ArchiveFixture::tree(f.store.bankDir("Dub")) == before);
    CHECK(f.store.bankDir("Dub").getChildFile("bank.json").loadFileAsString() == json);
    CHECK(f.store.loadPreset("Dub (2)", "One").result.ok());

    SECTION("a folder without bank.json also takes the name")
    {
        f.store.bankDir("Dub (4)").createDirectory();
        REQUIRE(importBank(f.store, target, imported).ok());
        CHECK(imported == "Dub (5)");
        CHECK(f.store.bankDir("Dub (4)").getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0);
    }
}

TEST_CASE("zip import rejects path traversal, symlinks and oversized entries", "[bank][archive][hardening]")
{
    ArchiveFixture f;
    const auto json = emptyBankJson();
    juce::String imported = "unchanged";

    SECTION("path traversal and other unsafe paths")
    {
        const juce::StringArray evil { "../evil.txt", "/abs.txt", "C:/x.txt", "bank/../../x", "B/samples/../../x.wav",
                                       "B\\..\\x.wav", "B/./bank.json", "B//x", "B/a:b", "B/con", "B/nul.txt",
                                       "B/x ", "B/end.", "B/..", "B/a|b", "../" };
        for (auto& name : evil)
        {
            INFO("entry " << name);
            const auto zipFile = handZip(f.zip("evil.zip"), { { "B/bank.json", json }, { name, "x" } });
            const auto r = importBank(f.store, zipFile, imported);
            CHECK(r.error == Error::ArchiveInvalid);
            CHECK(r.message.isNotEmpty());
            CHECK(imported == "unchanged");
            CHECK_FALSE(f.store.root().exists());
            CHECK_FALSE(f.dir.getChildFile("evil.txt").exists());
            CHECK_FALSE(f.dir.getChildFile("x").exists());
            CHECK_FALSE(f.dir.getChildFile("x.wav").exists());
        }
    }
    SECTION("a symlink entry, also among skipped files")
    {
        for (const char* linkName : { "A/link", "A/bank.json", "A/.DS_Store", "__MACOSX/A/._link" })
        {
            INFO("symlink " << linkName);
            auto zipFile = handZip(f.zip("link.zip"), { { "A/bank.json", json }, { "A/link", "/etc/passwd" },
                                                        { "A/.DS_Store", "x" }, { "__MACOSX/A/._link", "x" } });
            patchAsSymlink(zipFile, linkName);
            const auto r = importBank(f.store, zipFile, imported);
            CHECK(r.error == Error::ArchiveInvalid);
            CHECK(r.message.isNotEmpty());
            CHECK(imported == "unchanged");
            CHECK_FALSE(f.store.root().exists());
        }
    }
    SECTION("oversized declared entries")
    {
        auto zipFile = handZip(f.zip("big.zip"), { { "A/bank.json", json } });
        patchDeclaredSize(zipFile, "A/bank.json", 0xfffffff0u);
        CHECK(importBank(f.store, zipFile, imported).error == Error::ArchiveTooLarge);
        CHECK_FALSE(f.store.root().exists());

        // Auch eine übersprungene Datei zählt zur Gesamtgröße.
        zipFile = handZip(f.zip("bomb.zip"), { { "A/bank.json", json }, { "A/.DS_Store", "x" } });
        patchDeclaredSize(zipFile, "A/.DS_Store", 0xfffffff0u);
        CHECK(importBank(f.store, zipFile, imported).error == Error::ArchiveTooLarge);
        CHECK_FALSE(f.store.root().exists());
        CHECK(imported == "unchanged");
    }
    SECTION("an entry with more data than it declares")
    {
        REQUIRE(f.store.createBank("Keep").ok());
        const auto padded = "{\"version\": 1, \"presets\": [], \"pad\": \"" + juce::String::repeatedString("x", 5000) + "\"}";
        const auto zipFile = handZip(f.zip("lie.zip"), { { "A/bank.json", padded } });
        patchDeclaredSize(zipFile, "A/bank.json", 10);
        CHECK(importBank(f.store, zipFile, imported).error == Error::ArchiveInvalid);
        CHECK(f.store.root().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1);
        CHECK(imported == "unchanged");
    }
}

TEST_CASE("Archive: a zip with two top-level folders, no bank.json, or a foreign entry is rejected", "[bank][archive][hardening]")
{
    ArchiveFixture f;
    const auto json = emptyBankJson();
    const std::vector<std::vector<std::pair<juce::String, juce::String>>> cases {
        { { "A/bank.json", json }, { "B/bank.json", json } },
        { { "A/bank.json", json }, { "B/x.txt", "x" } },
        { { "A/notbank.txt", "x" } },
        { { "A/bank.json", json }, { "A/extra/readme.txt", "x" } },
        { { "A/bank.json", json }, { "A/samples/a.wav", "x" } },
        { { "A/bank.json", json }, { "A/samples/", "" } },
        { { "__MACOSX/A/bank.json", json } },
        { { "A/bank.json", json }, { ".DS_Store", "x" } },
        { { "A/bank.json", json }, { "A/bank.json", json } },
        { { "bank.json", json } },
        { { "con/bank.json", json } },
        { { "nul.txt/bank.json", json } },
        { { "A/", "" } },
    };
    for (std::size_t i = 0; i < cases.size(); ++i)
    {
        INFO("case " << i);
        const auto zipFile = handZip(f.zip("bad.zip"), cases[i]);
        juce::String imported;
        const auto r = importBank(f.store, zipFile, imported);
        CHECK(r.error == Error::ArchiveInvalid);
        CHECK(r.message.isNotEmpty());
        CHECK_FALSE(f.store.root().exists());
    }

    SECTION("not a zip at all")
    {
        const auto junk = f.zip("junk.zip");
        REQUIRE(junk.replaceWithText("no zip"));
        juce::String imported;
        CHECK(importBank(f.store, junk, imported).error == Error::ArchiveInvalid);
        CHECK(importBank(f.store, f.zip("missing.zip"), imported).error == Error::ArchiveInvalid);
        CHECK_FALSE(f.store.root().exists());
    }
    SECTION("a folder entry for the bank is fine")
    {
        const auto zipFile = handZip(f.zip("dirs.zip"), { { "A/", "" }, { "A/bank.json", json } });
        juce::String imported;
        REQUIRE(importBank(f.store, zipFile, imported).ok());
        CHECK(imported == "A");
        CHECK(f.store.listBanks() == juce::StringArray { "A" });
    }
}

TEST_CASE("Archive: a too-new or damaged bank.json is rejected", "[bank][archive]")
{
    ArchiveFixture f;
    REQUIRE(f.store.createBank("Keep").ok());
    const auto zipFile = handZip(f.zip("new.zip"), { { "A/bank.json", "{\"version\": 99, \"presets\": []}" } });
    juce::String imported;
    const auto r = importBank(f.store, zipFile, imported);
    CHECK(r.error == Error::BankTooNew);
    CHECK(r.message.isNotEmpty());
    CHECK(f.store.listBanks() == juce::StringArray { "Keep" });

    const auto damaged = handZip(f.zip("damaged.zip"), { { "A/bank.json", "{ not json" } });
    CHECK(importBank(f.store, damaged, imported).error == Error::BankUnreadable);
    CHECK(f.store.listBanks() == juce::StringArray { "Keep" });
    CHECK(f.store.root().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1);
}

TEST_CASE("Archive: a zip over the entry or size limit is rejected", "[bank][archive][hardening]")
{
    ArchiveFixture f;
    const auto json = emptyBankJson();
    juce::String imported;

    SECTION("defaults")
    {
        CHECK(kMaxArchiveEntries == 2048);
        CHECK(kMaxArchiveBytes == juce::int64(1024) * 1024 * 1024);
        CHECK(kMaxBankJsonBytes == juce::int64(32) * 1024 * 1024);
    }
    SECTION("entries")
    {
        std::vector<std::pair<juce::String, juce::String>> entries { { "A/bank.json", json } };
        for (int i = 0; i < 4; ++i)
            entries.push_back({ "A/skipped" + juce::String(i) + ".txt", "x" });
        const auto zipFile = handZip(f.zip("many.zip"), entries);
        CHECK(importBank(f.store, zipFile, imported, { 4, kMaxArchiveBytes }).error == Error::ArchiveTooLarge);
        CHECK_FALSE(f.store.root().exists());
        REQUIRE(importBank(f.store, zipFile, imported, { 5, kMaxArchiveBytes }).ok());
    }
    SECTION("bytes")
    {
        const auto big = juce::String::repeatedString("x", 1000);
        const auto zipFile = handZip(f.zip("big.zip"), { { "A/bank.json", json }, { "A/readme.txt", big } });
        const auto total = static_cast<juce::int64>(json.getNumBytesAsUTF8()) + 1000;
        const auto r = importBank(f.store, zipFile, imported, { kMaxArchiveEntries, total - 1 });
        CHECK(r.error == Error::ArchiveTooLarge);
        CHECK(r.message.isNotEmpty());
        CHECK_FALSE(f.store.root().exists());
        REQUIRE(importBank(f.store, zipFile, imported, { kMaxArchiveEntries, total }).ok());
    }
    SECTION("bank.json has its own size limit")
    {
        const auto bigJson = "{\"version\": 1, \"presets\": [], \"pad\": \"" + juce::String::repeatedString("x", 2000) + "\"}";
        const auto zipFile = handZip(f.zip("bigjson.zip"), { { "A/bank.json", bigJson } });
        const auto size = static_cast<juce::int64>(bigJson.getNumBytesAsUTF8());
        const auto r = importBank(f.store, zipFile, imported, { kMaxArchiveEntries, kMaxArchiveBytes, size - 1 });
        CHECK(r.error == Error::ArchiveTooLarge);
        CHECK(r.message.contains("bank.json"));
        CHECK_FALSE(f.store.root().exists());
        REQUIRE(importBank(f.store, zipFile, imported, { kMaxArchiveEntries, kMaxArchiveBytes, size }).ok());
    }
    SECTION("a deeply nested bank.json under the size limit is damaged, not a crash")
    {
        const auto zipFile = handZip(f.zip("deep.zip"), { { "A/bank.json", juce::String::repeatedString("[", 100000) } });
        CHECK(importBank(f.store, zipFile, imported).error == Error::BankUnreadable);
        CHECK(f.store.root().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0);
    }
}

TEST_CASE("Archive: a failed import leaves no temporary folder behind", "[bank][archive]")
{
    ArchiveFixture f;
    f.makeBank();
    const auto before = ArchiveFixture::tree(f.store.root());

    const std::vector<std::pair<juce::String, juce::String>> failing[] = {
        { { "A/bank.json", "{\"version\": 99, \"presets\": []}" } },
        { { "A/bank.json", "{ not json" } },
        { { "A/bank.json", emptyBankJson() }, { "A/extra/x", "x" } },
    };
    for (auto& entries : failing)
    {
        const auto zipFile = handZip(f.zip("fail.zip"), entries);
        juce::String imported;
        CHECK_FALSE(importBank(f.store, zipFile, imported).ok());
        CHECK(ArchiveFixture::tree(f.store.root()) == before);
    }
}

TEST_CASE("Archive: import skips system files and __MACOSX, but still rejects unsafe names among them", "[bank][archive][hardening]")
{
    ArchiveFixture f;
    const auto zipFile = handZip(f.zip("mac.zip"), {
                                                       { "B/", "" },
                                                       { "B/bank.json", emptyBankJson() },
                                                       { "B/.DS_Store", "ds" },
                                                       { "B/Thumbs.db", "th" },
                                                       { "B/desktop.ini", "ini" },
                                                       { "B/._bank.json", "rsrc" },
                                                       { "__MACOSX/", "" },
                                                       { "__MACOSX/B/._bank.json", "rsrc" },
                                                   });
    juce::String imported;
    const auto r = importBank(f.store, zipFile, imported);
    REQUIRE(r.message == "");
    REQUIRE(r.ok());
    CHECK(imported == "B");
    CHECK(f.store.listBanks() == juce::StringArray { "B" });
    CHECK(ArchiveFixture::tree(f.store.root()) == std::set<juce::String> { "B", "B/bank.json" });

    const juce::StringArray hostile { "__MACOSX/../evil.txt", "__MACOSX/B/a:b", "__MACOSX\\x", "B/._../x", "B/../.DS_Store",
                                      "__MACOSX//B/._a" };
    for (auto& name : hostile)
    {
        INFO("entry " << name);
        const auto bad = handZip(f.zip("evil.zip"), { { "C/bank.json", emptyBankJson() }, { name, "x" } });
        juce::String none = "unchanged";
        const auto rejected = importBank(f.store, bad, none);
        CHECK(rejected.error == Error::ArchiveInvalid);
        CHECK(none == "unchanged");
        CHECK(f.store.listBanks() == juce::StringArray { "B" });
        CHECK_FALSE(f.dir.getChildFile("evil.txt").exists());
    }
}
