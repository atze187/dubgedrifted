// Werksbank: Inhalt, Metadaten, Klang (offline durch den echten Prozessor), Schreibschutz, reservierter Name.
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/ParameterLayout.h"
#include "plugin/presets/BankFormat.h"
#include "plugin/presets/BankStore.h"
#include "plugin/presets/FactoryBank.h"
#include "tests/plugin/BankTestUtil.h"
#include "tools/make_factory_bank/FactoryPresets.h"

using namespace dd;
using namespace dd::factory;

namespace {

struct Fixture
{
    juce::ScopedJuceInitialiser_GUI gui;
};

const Bank& factoryBank()
{
    static const Bank bank = [] {
        auto parsed = bankFromJson(factoryBankJson());
        return parsed.bank ? *parsed.bank : Bank{};
    }();
    return bank;
}

// Rendert jedes Preset einmal (10 s, ohne MIDI) und teilt das Ergebnis zwischen den Tests.
const std::vector<Stats>& tenSecondStats()
{
    static const std::vector<Stats> stats = [] {
        std::vector<Stats> v;
        for (const auto& p : factoryBank().presets)
            v.push_back(analyse(renderPreset(p, 10.0)));
        return v;
    }();
    return stats;
}

constexpr double kCeilingDb = -0.3; // Limiter-Decke (Spec 3.6)

bool hasAutoOsc(const Preset& p)
{
    auto* o = p.parameters.getDynamicObject();
    if (o == nullptr)
        return false;
    for (int i = 1; i <= 4; ++i)
    {
        const juce::String n(i);
        const double mode = o->getProperty(juce::Identifier("dd.osc" + n + ".mode"));
        const bool mute = o->getProperty(juce::Identifier("dd.osc" + n + ".mute"));
        const double level = o->getProperty(juce::Identifier("dd.osc" + n + ".level"));
        if (mode == 0.0 && !mute && level > 0.0)
            return true;
    }
    return false;
}

int usedSlots(const Preset& p) // belegte Slots mit Quelle und Ziel
{
    int n = 0;
    for (const auto& s : p.state.slots)
        n += (s.on && s.source != Source::None && s.target != Target::Count) ? 1 : 0;
    return n;
}

double number(const Preset& p, const char* id)
{
    auto* o = p.parameters.getDynamicObject();
    return o != nullptr ? static_cast<double>(o->getProperty(juce::Identifier(id))) : 0.0;
}

} // namespace

TEST_CASE("factory bank parses without skipped entries", "[factory]")
{
    const auto parsed = bankFromJson(factoryBankJson());
    REQUIRE(parsed.bank.has_value());
    CHECK(parsed.skipped == 0);
    CHECK_FALSE(parsed.tooNew);
    CHECK(parsed.bank->readOnly);
    CHECK_FALSE(parsed.bank->presets.empty());

    const auto banks = loadFactoryBanks();
    REQUIRE(banks.size() == 1);
    CHECK(banks[0].readOnly);
    CHECK(banks[0].presets.size() == parsed.bank->presets.size());
}

TEST_CASE("at least 20 and at most 30 presets", "[factory]")
{
    const auto n = factoryBank().presets.size();
    CHECK(n >= 20);
    CHECK(n <= 30);
    CHECK(n == 24);
}

TEST_CASE("every category has at least 3 presets", "[factory]")
{
    std::map<Category, int> count;
    for (const auto& p : factoryBank().presets)
        ++count[p.category];
    for (int c = 0; c < kNumCategories; ++c)
        CHECK(count[static_cast<Category>(c)] >= 3);
    // Vier je Kategorie.
    for (int c = 0; c < kNumCategories; ++c)
        CHECK(count[static_cast<Category>(c)] == 4);
}

TEST_CASE("names are unique and fit the preset name rules", "[factory]")
{
    std::set<juce::String> seen;
    for (const auto& p : factoryBank().presets)
    {
        INFO(p.name);
        CHECK(p.name.isNotEmpty());
        CHECK(p.name.length() <= kMaxPresetNameLength);
        CHECK(p.name == sanitizeName(p.name, kMaxPresetNameLength));
        CHECK(seen.insert(p.name.toLowerCase()).second);
    }
    for (const char* name : {"Frozen Horizon", "Endless Fog", "Arctic Sleep", "Deep Reactor", "Black Resonance",
                             "Echo Clouds", "Dub Nebula", "Feedback Rain", "Crystal Bloom", "Frozen Choir",
                             "Quantum Delay", "Controlled Chaos", "Pulse Garden", "Slow Ratchet", "Tidal Loom",
                             "Clockwork Haze"})
        CHECK(seen.count(juce::String(name).toLowerCase()) == 1);
}

TEST_CASE("metadata is complete: tags from the vocabulary, author, description, fixed distinct seeds", "[factory]")
{
    const juce::StringArray vocabulary{"Ambient", "Drone", "Dub",        "Shimmer",      "Dark",
                                       "Bright",  "Slow",  "Rhythmic",   "Experimental", "Generative"};
    std::set<std::uint32_t> seeds;
    for (const auto& p : factoryBank().presets)
    {
        INFO(p.name);
        CHECK(p.tags.size() >= 2);
        CHECK(p.tags.size() <= 5);
        for (const auto& t : p.tags)
        {
            INFO(t);
            CHECK(vocabulary.contains(t, false));
        }
        CHECK(p.author == "Dubgedrifted");
        CHECK(p.description.trim().length() > 20);
        CHECK(p.description.length() <= kMaxDescriptionLength);
        CHECK_FALSE(p.state.randomSeedOnLoad);
        CHECK(p.state.seed != 0);
        CHECK(seeds.insert(p.state.seed).second);
        CHECK(p.state.groupNames.size() == 4);
    }
}

TEST_CASE("every preset renders finite non-silent audio for 10 seconds", "[factory][render]")
{
    Fixture fx;
    const auto& stats = tenSecondStats();
    const auto& presets = factoryBank().presets;
    REQUIRE(stats.size() == presets.size());
    for (std::size_t i = 0; i < presets.size(); ++i)
    {
        INFO(presets[i].name << " rms " << stats[i].rmsDb << " dBFS, peak " << stats[i].peakDb << " dBFS");
        CHECK(stats[i].finite);
        CHECK(stats[i].rmsDb > -36.0);
        CHECK(stats[i].rmsDb < -12.0);
        CHECK(stats[i].peakDb < kCeilingDb);
        // Kein Dauerlauf am Limiter: Spitzen über -1 dBFS höchstens 5 % der Zeit.
        CHECK(stats[i].fractionAboveMinus1 <= 0.05);
    }
}

TEST_CASE("no preset needs midi to make sound", "[factory][render]")
{
    Fixture fx;
    const auto& stats = tenSecondStats();
    const auto& presets = factoryBank().presets;
    REQUIRE(stats.size() == presets.size());
    int checked = 0;
    for (std::size_t i = 0; i < presets.size(); ++i)
    {
        const auto c = presets[i].category;
        if (c == Category::RhythmicMotion || c == Category::Experimental)
            continue;
        ++checked;
        INFO(presets[i].name);
        CHECK(hasAutoOsc(presets[i]));
        CHECK(stats[i].rmsDb > -60.0); // ohne MIDI gerendert
    }
    CHECK(checked == 16);
}

TEST_CASE("presets are modulated and playable", "[factory]")
{
    int customOrders = 0, bypassed = 0, customGroupNames = 0, randomnessLfos = 0, hostLocked = 0;
    for (const auto& p : factoryBank().presets)
    {
        INFO(p.name);
        CHECK(usedSlots(p) >= 3);
        // Spielbar: mindestens ein Oszillator reagiert auf MIDI (Modus MIDI oder BOTH).
        bool playable = false;
        for (int i = 1; i <= 4; ++i)
            playable = playable || number(p, ("dd.osc" + juce::String(i) + ".mode").toRawUTF8()) >= 1.0;
        CHECK(playable);
        // Bei ausgeschalteter Gruppe darf trotzdem kein Slot-Zustand ungültig sein.
        for (const auto& s : p.state.slots)
            if (s.on)
            {
                CHECK(s.source != Source::None);
                CHECK(s.target != Target::Count);
            }
        customOrders += p.state.order != defaultFxOrder() ? 1 : 0;
        bypassed += std::count(p.state.bypass.begin(), p.state.bypass.end(), true) > 0 ? 1 : 0;
        for (int g = 0; g < 4; ++g)
        {
            if (p.state.groupNames[static_cast<std::size_t>(g)] != defaultGroupName(g))
            {
                ++customGroupNames;
                break;
            }
        }
        for (int l = 1; l <= 4; ++l)
        {
            const juce::String n(l);
            if (number(p, ("dd.lfo" + n + ".rateDrift").toRawUTF8()) > 0.0
                && number(p, ("dd.lfo" + n + ".depthDrift").toRawUTF8()) > 0.0
                && number(p, ("dd.lfo" + n + ".shapeDrift").toRawUTF8()) > 0.0)
            {
                ++randomnessLfos;
                break;
            }
        }
        if (p.category == Category::RhythmicMotion)
        {
            bool syncLfo = false;
            for (int l = 1; l <= 4; ++l)
            {
                const juce::String n(l);
                syncLfo = syncLfo || number(p, ("dd.lfo" + n + ".sync").toRawUTF8()) >= 0.5;
                hostLocked += number(p, ("dd.lfo" + n + ".hostLock").toRawUTF8()) >= 0.5 ? 1 : 0;
            }
            CHECK(syncLfo);
        }
        if (p.category == Category::DubAtmospheres)
        {
            const double fb = number(p, "dd.delay.feedback");
            CHECK(fb >= 0.5);
            CHECK(fb <= 0.95);
            CHECK(number(p, "dd.delay.mix") >= 0.25);
        }
    }
    CHECK(customOrders >= 6);
    CHECK(bypassed >= 2);
    CHECK(customGroupNames >= 4);
    CHECK(randomnessLfos >= 4);
    CHECK(hostLocked >= 1);
}

TEST_CASE("factory presets survive a json round trip unchanged", "[factory]")
{
    const auto first = bankFromJson(factoryBankJson());
    REQUIRE(first.bank.has_value());
    const auto text = bankToJson(*first.bank);
    const auto second = bankFromJson(text);
    REQUIRE(second.bank.has_value());
    CHECK(second.skipped == 0);
    CHECK(bankToJson(*second.bank) == text);
    // Der eingebettete Text ist bereits kanonisch (so schreibt das Werkzeug ihn).
    CHECK(text.trim() == factoryBankJson().trim());
    for (std::size_t i = 0; i < first.bank->presets.size(); ++i)
        CHECK(presetFingerprint(first.bank->presets[i]) == presetFingerprint(second.bank->presets[i]));
}

TEST_CASE("factory bank is read-only", "[factory][store]")
{
    ddtest::TempDir tmp("dd-factory-ro");
    const auto parsed = bankFromJson(factoryBankJson());
    REQUIRE(parsed.bank.has_value());
    CHECK(parsed.bank->readOnly);
    CHECK(factoryBankJson().contains("\"readOnly\": true"));

    // Auf der Platte (Kopie in einem Nutzerordner): Speichern und Löschen werden abgelehnt.
    BankStore store(tmp.dir);
    const auto dir = store.bankDir("FactoryCopy");
    REQUIRE(dir.createDirectory().wasOk());
    REQUIRE(dir.getChildFile(BankStore::kBankFileName).replaceWithText(factoryBankJson()));
    const auto before = dir.getChildFile(BankStore::kBankFileName).loadFileAsString();
    CHECK(store.savePreset("FactoryCopy", ddtest::makePreset("Mine"), false).error == BankStore::Error::ReadOnly);
    CHECK(store.savePreset("FactoryCopy", ddtest::makePreset("Frozen Horizon"), true).error
          == BankStore::Error::ReadOnly);
    CHECK(store.deletePreset("FactoryCopy", "Frozen Horizon").error == BankStore::Error::ReadOnly);
    CHECK(dir.getChildFile(BankStore::kBankFileName).loadFileAsString() == before);

    // Und die geladene Werksbank trägt das Flag auch ohne Datei.
    for (const auto& b : loadFactoryBanks())
        CHECK(b.readOnly);
}

TEST_CASE("the name Factory is reserved for the factory bank", "[factory][store]")
{
    CHECK(juce::String(BankStore::kFactoryBankName) == "Factory");
    for (const char* name : {"Factory", "factory", "FACTORY", "FaCtOrY"})
    {
        INFO(name);
        CHECK(bankNameProblem(name, {}).isNotEmpty());
    }
    CHECK(bankNameProblem("Factory Extras", {}).isEmpty());
    CHECK(bankNameProblem("My Factory", {}).isEmpty());

    ddtest::TempDir tmp("dd-factory-name");
    BankStore store(tmp.dir);
    CHECK(store.createBank("Factory").error == BankStore::Error::InvalidName);
    CHECK(store.createBank("factory").error == BankStore::Error::InvalidName);
    CHECK(store.listBanks().isEmpty());
    CHECK(store.createBank("My Bank").ok());
}

TEST_CASE("rendering a preset twice gives bit-identical audio", "[factory][render]")
{
    Fixture fx;
    for (const auto& p : factoryBank().presets)
    {
        INFO(p.name);
        const auto a = renderPreset(p, 2.0);
        const auto b = renderPreset(p, 2.0);
        CHECK(a.left == b.left);
        CHECK(a.right == b.right);
    }
}

TEST_CASE("playing a note keeps every preset finite and below the limiter ceiling", "[factory][render]")
{
    Fixture fx;
    for (const auto& p : factoryBank().presets)
    {
        const auto s = analyse(renderPreset(p, 4.0, true));
        INFO(p.name << " rms " << s.rmsDb << " dBFS, peak " << s.peakDb << " dBFS");
        CHECK(s.finite);
        CHECK(s.rmsDb > -60.0);
        CHECK(s.peakDb < kCeilingDb);
        CHECK(s.fractionAboveMinus1 <= 0.05);
    }
}

TEST_CASE("the embedded bank matches the generator definition", "[factory]")
{
    Fixture fx;
    const auto generated = buildFactoryBank();
    const auto& stored = factoryBank();
    REQUIRE(generated.presets.size() == stored.presets.size());
    for (std::size_t i = 0; i < stored.presets.size(); ++i)
    {
        const auto& a = generated.presets[i];
        const auto& b = stored.presets[i];
        INFO(b.name << ": run dd_make_factory_bank to regenerate plugin/presets/factory/Factory.bank.json");
        CHECK(a.name == b.name);
        CHECK(a.category == b.category);
        CHECK(a.tags == b.tags);
        CHECK(a.author == b.author);
        CHECK(a.description == b.description);
        // Slot 1..8: der Amount kommt aus den Parametern (siehe PresetValues.h), hier nicht maßgeblich.
        auto sa = a.state, sb = b.state;
        for (std::size_t s = 0; s < 8; ++s)
            sa.slots[s].amount = sb.slots[s].amount = 0.0f;
        CHECK(sa == sb);
        // Zahlen: Rundung auf 6 Stellen, Plattformunterschiede der Skalierung dürfen eine Stelle abweichen.
        for (const auto& id : parameterIds())
        {
            const double x = number(a, id.toRawUTF8()), y = number(b, id.toRawUTF8());
            INFO(id);
            CHECK(std::abs(x - y) <= 1e-4 * std::max(1.0, std::abs(y)));
        }
    }
}

TEST_CASE("no factory preset loads with freeze enabled", "[factory]")
{
    // Ein eingefrorener, leerer Hallraum bleibt stumm (Eingang gesperrt): Freeze ist eine Spielgeste.
    for (const auto& p : factoryBank().presets)
    {
        INFO(p.name);
        CHECK(number(p, "dd.reverb.freeze") < 0.5);
    }
}

TEST_CASE("frozen presets keep a long decay", "[factory]")
{
    int found = 0;
    for (const auto& p : factoryBank().presets)
        if (p.name == "Frozen Horizon" || p.name == "Frozen Choir")
        {
            ++found;
            INFO(p.name);
            CHECK(number(p, "dd.reverb.decay") >= 25.0);
            CHECK(p.description.length() <= 200);
            CHECK(p.description.containsIgnoreCase("freeze"));
        }
    CHECK(found == 2);
}

TEST_CASE("the space block is audible in the frozen presets", "[factory][render]")
{
    Fixture fx;
    for (const char* name : {"Frozen Horizon", "Frozen Choir"})
    {
        const Preset* preset = nullptr;
        for (const auto& p : factoryBank().presets)
            if (p.name == name)
                preset = &p;
        REQUIRE(preset != nullptr);
        auto bypassed = *preset;
        bypassed.state.bypass[static_cast<std::size_t>(FxBlock::Space)] = true;
        const auto a = renderPreset(*preset, 6.0);
        const auto b = renderPreset(bypassed, 6.0);
        REQUIRE(a.left.size() == b.left.size());
        double sum = 0.0;
        for (std::size_t i = 0; i < a.left.size(); ++i)
        {
            const double dl = static_cast<double>(a.left[i]) - b.left[i];
            const double dr = static_cast<double>(a.right[i]) - b.right[i];
            sum += dl * dl + dr * dr;
        }
        const double diffDb = 20.0 * std::log10(std::sqrt(sum / static_cast<double>(2 * a.left.size())) + 1e-12);
        INFO(name << ": difference with Space bypassed " << diffDb << " dBFS");
        // Rand: Unterschied größer als -40 dBFS (Klang ist etwa -20 dBFS), ein stummer Space-Block ergibt ~ -240.
        CHECK(diffDb > -40.0);
    }
}

TEST_CASE("every rhythmic motion preset has a tempo-synced square or sample-and-hold LFO", "[factory]")
{
    int count = 0, hostLocked = 0;
    for (const auto& p : factoryBank().presets)
    {
        if (p.category != Category::RhythmicMotion)
            continue;
        ++count;
        bool found = false;
        for (int l = 1; l <= 4; ++l)
        {
            const juce::String n(l);
            const int shape = static_cast<int>(number(p, ("dd.lfo" + n + ".shape").toRawUTF8()));
            const bool synced = number(p, ("dd.lfo" + n + ".sync").toRawUTF8()) >= 0.5;
            found = found || (synced && (shape == 4 /* Square */ || shape == 6 /* Sample & Hold */));
            hostLocked += number(p, ("dd.lfo" + n + ".hostLock").toRawUTF8()) >= 0.5 ? 1 : 0;
        }
        INFO(p.name);
        CHECK(found);
    }
    CHECK(count == 4);
    CHECK(hostLocked >= 1);
}
