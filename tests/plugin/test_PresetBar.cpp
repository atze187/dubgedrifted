// PresetBar: Bänke, Filter, Laden mit Rückfrage, Speichern (Werksbank schreibgeschützt), Seed-Modus,
// beschädigte Bank. Jeder Bank-Ordner ist ein Temp-Ordner (nie die echten Dokumente).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ParameterLayout.h"
#include "plugin/presets/BankFormat.h"
#include "plugin/presets/BankStore.h"
#include "plugin/presets/FactoryBank.h"
#include "plugin/ui/Editor.h"
#include "plugin/ui/PresetBar.h"
#include "tests/plugin/BankTestUtil.h"
#include "tests/plugin/PluginTestUtil.h"

using namespace dd;
using ddtest::setParam;
using Bar = ui::PresetBar;

namespace {

// Ein Preset mit dem vollständigen Klang eines frischen Prozessors plus Abweichungen.
Preset full(const juce::String& name, Category category, const juce::StringArray& tags, const juce::String& author,
            double cutoff, std::uint32_t seed)
{
    DubgedriftedProcessor tmp;
    setParam(tmp.parameters(), "dd.filter.cutoff", static_cast<float>(cutoff));
    auto s = tmp.getPluginState();
    s.seed = seed;
    tmp.setPluginState(s);
    return tmp.captureCurrent(name, category, tags, author, "desc");
}

struct Rig
{
    juce::ScopedJuceInitialiser_GUI gui;
    ddtest::TempDir tmp{"dd-presetbar"};
    DubgedriftedProcessor proc;
    BankStore store{tmp.dir};

    Rig() { proc.setPresetRoot(tmp.dir); }

    void bank(const juce::String& name, const std::vector<Preset>& presets)
    {
        REQUIRE(store.createBank(name).ok());
        for (const auto& p : presets)
            REQUIRE(store.savePreset(name, p, false).ok());
    }

    float raw(const juce::String& id) { return proc.parameters().getRawParameterValue(id)->load(); }
};

} // namespace

TEST_CASE("loading with unsaved changes asks first", "[presetbar]")
{
    Rig r;
    r.bank("Mine", {full("One", Category::Drones, {"dark"}, "Me", 500.0, 11), full("Two", Category::Drones, {}, "Me", 3000.0, 22)});
    Bar bar(r.proc);
    bar.selectBank("Mine");
    bar.requestLoad("One");
    REQUIRE(bar.mode() == Bar::Mode::Normal);
    REQUIRE(bar.activePresetName() == "One");
    CHECK_FALSE(bar.hasUnsavedChanges());

    // Unverändert: lädt ohne Frage.
    bar.requestLoad("Two");
    CHECK(bar.mode() == Bar::Mode::Normal);
    CHECK(bar.activePresetName() == "Two");
    bar.requestLoad("One");
    REQUIRE(bar.activePresetName() == "One");

    setParam(r.proc.parameters(), "dd.reverb.mix", 0.81f);
    REQUIRE(bar.hasUnsavedChanges());
    const float changed = r.raw("dd.reverb.mix");

    SECTION("cancel keeps the changed sound")
    {
        bar.requestLoad("Two");
        CHECK(bar.mode() == Bar::Mode::ConfirmLoad);
        CHECK(r.raw("dd.reverb.mix") == changed);
        CHECK(bar.activePresetName() == "One");
        bar.answerLoad(Bar::Answer::Cancel);
        CHECK(bar.mode() == Bar::Mode::Normal);
        CHECK(bar.activePresetName() == "One");
        CHECK(r.raw("dd.reverb.mix") == changed);
    }
    SECTION("discard loads")
    {
        bar.loadNext(); // auch Vor/Zurück fragen
        CHECK(bar.mode() == Bar::Mode::ConfirmLoad);
        CHECK(bar.activePresetName() == "One");
        bar.answerLoad(Bar::Answer::Discard);
        CHECK(bar.mode() == Bar::Mode::Normal);
        CHECK(bar.activePresetName() == "Two");
        CHECK_FALSE(bar.hasUnsavedChanges());
        CHECK(r.raw("dd.filter.cutoff") == Catch::Approx(3000.0f).epsilon(1e-4));
    }
    SECTION("discard does not load when the sound changed after the question")
    {
        bar.requestLoad("Two");
        setParam(r.proc.parameters(), "dd.reverb.mix", 0.2f);
        bar.answerLoad(Bar::Answer::Discard);
        CHECK(bar.activePresetName() == "One");
        CHECK(bar.message().isNotEmpty());
    }
    SECTION("save writes the change into the preset, then loads")
    {
        bar.requestLoad("Two");
        bar.answerLoad(Bar::Answer::Save);
        CHECK(bar.activePresetName() == "Two");
        const auto stored = r.store.loadPreset("Mine", "One");
        REQUIRE(stored.result.ok());
        CHECK(static_cast<double>(stored.preset.parameters.getDynamicObject()->getProperty("dd.reverb.mix"))
              == Catch::Approx(changed).epsilon(1e-5));
        CHECK(stored.preset.tags == juce::StringArray {"dark"}); // Metadaten bleiben
    }
}

TEST_CASE("saving over the factory bank is redirected to save as", "[presetbar]")
{
    Rig r;
    r.bank("Mine", {});
    Bar bar(r.proc);
    REQUIRE(bar.bankNames()[0] == "Factory");
    bar.selectBank("Factory");
    CHECK(bar.selectedBankReadOnly());
    const auto factoryNames = bar.presetNames();
    REQUIRE(factoryNames.size() >= 20);
    bar.requestLoad(factoryNames[0]);
    REQUIRE(bar.activePresetName() == factoryNames[0]);
    setParam(r.proc.parameters(), "dd.reverb.mix", 0.13f);

    bar.requestSave();
    CHECK(bar.saveAsOpen()); // umgeleitet
    CHECK(r.store.listBanks() == juce::StringArray {"Mine"});
    CHECK(r.store.readBank("Mine").bank->presets.empty());

    auto details = bar.saveAsDefaults();
    CHECK(details.name == factoryNames[0]);
    CHECK(details.bank == "Mine"); // eine Nutzerbank, nie die Werksbank
    // In die Werksbank speichern wird abgelehnt (auch über den Namen in anderer Schreibweise).
    for (const char* name : {"Factory", "factory"})
    {
        auto d = details;
        d.bank = name;
        CHECK_FALSE(bar.submitSaveAs(d));
        CHECK(bar.message().isNotEmpty());
    }
    CHECK(r.store.listBanks() == juce::StringArray {"Mine"});
    // Die Werksbank ist unverändert.
    CHECK(BankStore::factoryBanks(factoryBankJson())[0].presets.size() == static_cast<std::size_t>(factoryNames.size()));

    REQUIRE(bar.submitSaveAs(details));
    CHECK_FALSE(bar.saveAsOpen());
    CHECK(bar.selectedBank() == "Mine");
    CHECK(bar.activePresetName() == factoryNames[0]);
    CHECK_FALSE(bar.hasUnsavedChanges());
    REQUIRE(r.store.loadPreset("Mine", factoryNames[0]).result.ok());

    // Löschen in der Werksbank wird abgelehnt.
    bar.selectBank("Factory");
    bar.requestLoad(factoryNames[1]);
    bar.requestDeleteActive();
    CHECK(bar.mode() == Bar::Mode::Normal);
    CHECK(bar.message().isNotEmpty());
    // Eine Bank "Factory" lässt sich nicht anlegen.
    CHECK_FALSE(bar.createBank("FACTORY"));
    CHECK_FALSE(bar.createBank("../evil"));
    CHECK(r.store.listBanks() == juce::StringArray {"Mine"});
}

TEST_CASE("category and tag filters narrow the list, search is case insensitive", "[presetbar]")
{
    Rig r;
    r.bank("Mine", {full("Deep Hum", Category::Drones, {"dark", "Slow"}, "Alice", 300.0, 1),
                    full("Bright Air", Category::Atmospheres, {"bright"}, "Bob", 9000.0, 2),
                    full("Dark Pulse", Category::RhythmicMotion, {"dark", "pulse"}, "Carol", 800.0, 3),
                    full("Shimmer Lake", Category::ShimmerSpaces, {"slow"}, "Alice", 4000.0, 4)});
    Bar bar(r.proc);
    bar.selectBank("Mine");
    CHECK(bar.presetNames() == juce::StringArray {"Deep Hum", "Bright Air", "Dark Pulse", "Shimmer Lake"});
    CHECK(bar.tagSuggestions() == juce::StringArray {"bright", "dark", "pulse", "Slow"});

    bar.setCategoryFilter(Category::Drones);
    CHECK(bar.presetNames() == juce::StringArray {"Deep Hum"});
    bar.setCategoryFilter(std::nullopt);
    bar.setTagFilter("DARK");
    CHECK(bar.presetNames() == juce::StringArray {"Deep Hum", "Dark Pulse"});
    bar.setCategoryFilter(Category::RhythmicMotion);
    CHECK(bar.presetNames() == juce::StringArray {"Dark Pulse"});
    bar.setCategoryFilter(std::nullopt);
    bar.setTagFilter({});

    bar.setSearchText("dArK");
    CHECK(bar.presetNames() == juce::StringArray {"Deep Hum", "Dark Pulse"}); // Name oder Tag
    bar.setSearchText("aLiCe");
    CHECK(bar.presetNames() == juce::StringArray {"Deep Hum", "Shimmer Lake"}); // Autor
    bar.setSearchText("shimmer spaces");
    CHECK(bar.presetNames() == juce::StringArray {"Shimmer Lake"}); // Kategorie
    bar.setSearchText("  ");
    CHECK(bar.presetNames().size() == 4);
    bar.setSearchText("nothing like this");
    CHECK(bar.presetNames().isEmpty());
    bar.setSearchText("slow");
    bar.setTagFilter("slow");
    bar.setCategoryFilter(Category::ShimmerSpaces);
    CHECK(bar.presetNames() == juce::StringArray {"Shimmer Lake"});
}

TEST_CASE("next and previous wrap around", "[presetbar]")
{
    Rig r;
    r.bank("Mine", {full("A", Category::Drones, {"x"}, "", 300.0, 1), full("B", Category::Atmospheres, {}, "", 400.0, 2),
                    full("C", Category::Drones, {"x"}, "", 500.0, 3), full("D", Category::Drones, {}, "", 600.0, 4)});
    Bar bar(r.proc);
    bar.selectBank("Mine");
    // Ohne aktives Preset: vor = das erste, zurück = das letzte.
    bar.loadNext();
    CHECK(bar.activePresetName() == "A");
    bar.loadPrevious();
    CHECK(bar.activePresetName() == "D"); // vom ersten zurück auf das letzte
    bar.loadNext();
    CHECK(bar.activePresetName() == "A"); // vom letzten vor auf das erste
    bar.loadNext();
    CHECK(bar.activePresetName() == "B");

    // Im gefilterten Liste (Tag x: A, C) wird nur dort gewandert.
    bar.setTagFilter("x");
    bar.loadNext(); // B ist nicht in der Liste: das erste
    CHECK(bar.activePresetName() == "A");
    bar.loadNext();
    CHECK(bar.activePresetName() == "C");
    bar.loadNext();
    CHECK(bar.activePresetName() == "A");
    bar.loadPrevious();
    CHECK(bar.activePresetName() == "C");
    CHECK(r.proc.getPluginState().seed == 3u);
}

TEST_CASE("load applies parameters, seed, order, slots and group names", "[presetbar]")
{
    Rig r;
    Preset p = full("Rich", Category::DubAtmospheres, {"dub"}, "Me", 1234.0, 4242);
    p.parameters = parametersWith(p.parameters, "dd.reverb.mix", 0.3);
    p.parameters = parametersWith(p.parameters, slotAmountId(0), -0.4);
    p.state.order = {FxBlock::Delay, FxBlock::Filter, FxBlock::Space, FxBlock::Texture};
    p.state.bypass = {false, true, false, true};
    p.state.slots[0] = {true, Source::Lfo1, Target::FilterCutoff, 0.0f, Source::None, true};
    p.state.slots[20] = {true, Source::Lfo1, Target::Osc2Level, -0.7f, Source::Drift2, false};
    p.state.groupOn = {true, false, true, false};
    p.state.groupNames = {"Pads", "Lead", "C", "D"};
    r.bank("Mine", {p});

    Bar bar(r.proc);
    bar.selectBank("Mine");
    bar.requestLoad("rich"); // Groß-/Kleinschreibung egal
    REQUIRE(bar.activePresetName() == "Rich");
    const auto s = r.proc.getPluginState();
    CHECK(s.seed == 4242u);
    CHECK_FALSE(s.randomSeedOnLoad);
    CHECK(s.order == p.state.order);
    CHECK(s.bypass == p.state.bypass);
    CHECK(s.slots[20].source == Source::Lfo1);
    CHECK(s.slots[20].target == Target::Osc2Level);
    CHECK(s.slots[20].amount == Catch::Approx(-0.7f));
    CHECK(s.slots[20].amountMod == Source::Drift2);
    CHECK(s.slots[0].target == Target::FilterCutoff);
    CHECK(s.groupOn == p.state.groupOn);
    CHECK(s.groupNames[0] == "Pads");
    CHECK(s.groupNames[1] == "Lead");
    CHECK(r.raw("dd.filter.cutoff") == Catch::Approx(1234.0f).epsilon(1e-4));
    CHECK(r.raw("dd.reverb.mix") == Catch::Approx(0.3f).epsilon(1e-5));
    CHECK(r.raw(slotAmountId(0)) == Catch::Approx(-0.4f).epsilon(1e-5));
    CHECK_FALSE(bar.hasUnsavedChanges());

    // Werkspresets laden mit Freeze aus (R18).
    bar.selectBank("Factory");
    for (const auto& name : bar.presetNames())
    {
        bar.requestLoad(name);
        INFO(name);
        CHECK(bar.activePresetName() == name);
        CHECK(r.raw("dd.reverb.freeze") < 0.5f);
    }
}

TEST_CASE("random seed on load changes the seed each time, fixed seed does not", "[presetbar]")
{
    Rig r;
    Preset fixed = full("Fixed", Category::Drones, {}, "", 500.0, 777);
    Preset random = full("Random", Category::Drones, {}, "", 500.0, 888);
    random.state.randomSeedOnLoad = true;
    r.bank("Mine", {fixed, random});
    Bar bar(r.proc);
    bar.selectBank("Mine");

    juce::Array<std::uint32_t> seeds;
    for (int i = 0; i < 4; ++i)
    {
        bar.requestLoad("Random");
        REQUIRE(bar.mode() == Bar::Mode::Normal); // nach dem Laden nicht "verändert"
        CHECK_FALSE(bar.hasUnsavedChanges());
        CHECK(r.proc.getPluginState().randomSeedOnLoad);
        seeds.addIfNotAlreadyThere(r.proc.getPluginState().seed);
        bar.requestLoad("Fixed");
        CHECK(r.proc.getPluginState().seed == 777u);
        CHECK_FALSE(r.proc.getPluginState().randomSeedOnLoad);
    }
    CHECK(seeds.size() == 4);
    CHECK_FALSE(seeds.contains(888u));

    // SAVE AS speichert den Schalter und den aktuellen Seed.
    bar.requestLoad("Fixed");
    auto d = bar.saveAsDefaults();
    CHECK_FALSE(d.randomSeedOnLoad);
    d.name = "Now Random";
    d.randomSeedOnLoad = true;
    REQUIRE(bar.submitSaveAs(d));
    const auto stored = r.store.loadPreset("Mine", "Now Random");
    REQUIRE(stored.result.ok());
    CHECK(stored.preset.state.randomSeedOnLoad);
    CHECK(stored.preset.state.seed == 777u);
    CHECK(r.proc.getPluginState().randomSeedOnLoad);
    CHECK_FALSE(bar.hasUnsavedChanges());
}

TEST_CASE("damaged bank shows a message and changes nothing", "[presetbar]")
{
    Rig r;
    r.bank("Good", {full("Fine", Category::Drones, {}, "", 2222.0, 5)});
    const auto broken = r.tmp.dir.getChildFile("Broken");
    REQUIRE(broken.createDirectory().wasOk());
    REQUIRE(broken.getChildFile("bank.json").replaceWithText("{ \"version\": 1, \"presets\": [ { \"name\": "));

    Bar bar(r.proc);
    bar.selectBank("Good");
    bar.requestLoad("Fine");
    REQUIRE(bar.activePresetName() == "Fine");
    setParam(r.proc.parameters(), "dd.delay.mix", 0.61f);
    const auto before = r.proc.currentFingerprint();
    const auto stateBefore = r.proc.getPluginState();

    REQUIRE(bar.bankNames().contains("Broken"));
    bar.selectBank("Broken");
    CHECK(bar.selectedBank() == "Broken");
    CHECK(bar.message().isNotEmpty());
    CHECK(bar.presetNames().isEmpty());
    bar.requestLoad("Fine");
    bar.loadNext();
    CHECK(bar.message().isNotEmpty());
    CHECK(r.proc.currentFingerprint() == before);
    CHECK(r.proc.getPluginState() == stateBefore);
    CHECK(r.proc.activePreset().bank == "Good");
    CHECK(r.proc.activePreset().name == "Fine");
    // Die Datei bleibt, wie sie war (nichts wird überschrieben).
    CHECK(broken.getChildFile("bank.json").loadFileAsString() == "{ \"version\": 1, \"presets\": [ { \"name\": ");
}

TEST_CASE("preset bar sits in the editor header at 900 and 1200 wide", "[presetbar][ui]")
{
    Rig r;
    std::unique_ptr<juce::AudioProcessorEditor> base(r.proc.createEditor());
    auto* ed = dynamic_cast<ui::Editor*>(base.get());
    REQUIRE(ed != nullptr);
    for (const auto size : {juce::Point<int>(1200, 760), juce::Point<int>(900, 560)})
    {
        ed->setSize(size.x, size.y);
        auto& bar = ed->presetBar();
        INFO(size.x);
        CHECK(bar.isVisible());
        CHECK(ed->presetBarSlot().getBounds().contains(bar.getBounds() + ed->presetBarSlot().getPosition()));
        CHECK(bar.getRight() + ed->presetBarSlot().getX() <= ed->viewButton(ui::Editor::View::Edit).getX());
        // Jedes sichtbare Teil liegt innerhalb der Leiste und hat eine Breite.
        for (auto* c : bar.getChildren())
            if (c->isVisible())
            {
                CHECK(bar.getLocalBounds().contains(c->getBounds()));
                CHECK(c->getWidth() > 8);
            }
    }
}

// Not part of the normal run: renders the header with the preset bar and the full Edit view with a
// factory preset loaded into DD_SNAPSHOT_DIR (run with "[.snapshot]").
TEST_CASE("preset bar and edit view snapshot", "[.snapshot]")
{
    Rig r;
    const auto dir = juce::SystemStats::getEnvironmentVariable("DD_SNAPSHOT_DIR", {});
    REQUIRE(dir.isNotEmpty());
    r.proc.setRateAndBufferSizeDetails(48000.0, 256);
    r.proc.prepareToPlay(48000.0, 256);
    std::unique_ptr<juce::AudioProcessorEditor> base(r.proc.createEditor());
    auto& ed = *dynamic_cast<ui::Editor*>(base.get());
    auto& bar = ed.presetBar();
    bar.selectBank("Factory");
    const auto names = bar.presetNames();
    REQUIRE(names.size() > 3);
    bar.requestLoad(names[3]);
    juce::AudioBuffer<float> buf(2, 256);
    for (int b = 0; b < 200; ++b)
    {
        juce::MidiBuffer midi;
        buf.clear();
        r.proc.processBlock(buf, midi);
    }
    for (const auto size : {juce::Point<int>(1200, 760), juce::Point<int>(900, 560)})
    {
        ed.setSize(size.x, size.y);
        ed.setView(ui::Editor::View::Edit);
        bar.refresh();
        ed.editView().tick(); // the 30 Hz timer does not run here: matrix and panels take the loaded state
        const auto write = [&dir](const juce::Image& img, const juce::String& name) {
            const auto file = juce::File(dir).getChildFile(name);
            file.deleteFile();
            juce::FileOutputStream out(file);
            juce::PNGImageFormat().writeImageToStream(img, out);
        };
        const int headerH = ed.editContent().getY();
        write(ed.createComponentSnapshot({0, 0, size.x, headerH + 4}), "header_" + juce::String(size.x) + ".png");
        write(ed.createComponentSnapshot(ed.getLocalBounds()), "edit_" + juce::String(size.x) + ".png");
    }
}

TEST_CASE("a failed save as leaves the live seed mode unchanged", "[presetbar]")
{
    Rig r;
    r.bank("Mine", {full("One", Category::Drones, {}, "", 500.0, 11)});
    // Ein Eintrag, den dieser Build überspringt: savePreset lehnt ab (BankHasUnreadableEntries), die
    // Prüfungen davor (Name, Bank lesbar) bestehen.
    const auto file = r.tmp.dir.getChildFile("Mine").getChildFile("bank.json");
    auto text = file.loadFileAsString();
    const int at = text.indexOf("\"presets\"");
    REQUIRE(at >= 0);
    const int open = text.indexOfChar(at, '[');
    REQUIRE(open >= 0);
    text = text.substring(0, open + 1) + " 42," + text.substring(open + 1);
    REQUIRE(file.replaceWithText(text));
    REQUIRE(r.store.readBank("Mine").skipped == 1);
    const auto written = file.loadFileAsString(); // replaceWithText schreibt CRLF

    Bar bar(r.proc);
    bar.selectBank("Mine");
    bar.requestLoad("One");
    REQUIRE(bar.activePresetName() == "One");
    REQUIRE_FALSE(r.proc.getPluginState().randomSeedOnLoad);
    auto d = bar.saveAsDefaults();
    d.name = "Two";
    d.randomSeedOnLoad = true;
    CHECK_FALSE(bar.submitSaveAs(d));
    CHECK(bar.message().isNotEmpty());
    CHECK_FALSE(r.proc.getPluginState().randomSeedOnLoad);
    CHECK_FALSE(bar.hasUnsavedChanges());
    CHECK(file.loadFileAsString() == written);
}

TEST_CASE("answering save on a factory preset opens save as and loads after it", "[presetbar]")
{
    Rig r;
    r.bank("Mine", {});
    Bar bar(r.proc);
    bar.selectBank("Factory");
    const auto names = bar.presetNames();
    REQUIRE(names.size() >= 2);
    bar.requestLoad(names[0]);
    REQUIRE(bar.activePresetName() == names[0]);
    setParam(r.proc.parameters(), "dd.reverb.mix", 0.42f);
    const float changed = r.raw("dd.reverb.mix");

    bar.requestLoad(names[1]);
    REQUIRE(bar.mode() == Bar::Mode::ConfirmLoad);
    bar.answerLoad(Bar::Answer::Save);
    CHECK(bar.saveAsOpen());
    CHECK(r.proc.activePreset().name == names[0]); // noch nicht geladen
    CHECK(r.raw("dd.reverb.mix") == changed);

    auto d = bar.saveAsDefaults();
    REQUIRE(d.bank == "Mine");
    REQUIRE(bar.submitSaveAs(d));
    // Gespeichert (mit der Änderung) und danach das gewünschte Werkspreset geladen.
    const auto stored = r.store.loadPreset("Mine", names[0]);
    REQUIRE(stored.result.ok());
    CHECK(static_cast<double>(stored.preset.parameters.getDynamicObject()->getProperty("dd.reverb.mix"))
          == Catch::Approx(changed).epsilon(1e-5));
    CHECK(r.proc.activePreset().bank == "Factory");
    CHECK(r.proc.activePreset().name == names[1]);
    CHECK_FALSE(bar.hasUnsavedChanges());
    CHECK(bar.mode() == Bar::Mode::Normal);
}
