// PluginState: Rundreise, tolerantes Lesen, Absicherung gegen feindliche Daten, lock-freie Übergabe.
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <thread>
#include <juce_data_structures/juce_data_structures.h>
#include "plugin/PluginState.h"
#include "plugin/StateHandoff.h"

using namespace dd;

namespace {

// Ein Zustand, in dem jedes Feld vom Standard abweicht.
PluginState richState()
{
    PluginState s;
    s.seed = 0xDEADBEEFu; // > INT32_MAX
    s.randomSeedOnLoad = true;
    s.order = {FxBlock::Delay, FxBlock::Space, FxBlock::Filter, FxBlock::Texture};
    s.bypass = {true, false, true, true};
    s.groupOn = {false, true, false, true};
    s.groupNames = {"Pads", juce::String::fromUTF8("Über Drift"), "C-Tab", "x"};
    s.ccAssignments = {74, 0, 11, 127, 2, 0, 64, 21};
    for (int i = 0; i < kNumSlots; ++i)
    {
        auto& slot = s.slots[static_cast<std::size_t>(i)];
        slot.on = (i % 3) != 0;
        slot.source = static_cast<Source>(1 + i % (static_cast<int>(Source::Count) - 1));
        slot.target = static_cast<Target>((i * 7) % static_cast<int>(Target::Count));
        slot.amount = -1.0f + 2.0f * static_cast<float>(i) / 31.0f + 0.001234567f * static_cast<float>(i % 2);
        slot.amount = std::clamp(slot.amount, -1.0f, 1.0f);
        slot.amountMod = (i % 4 == 0) ? Source::None : static_cast<Source>(i % static_cast<int>(Source::Count));
        slot.bipolarSource = (i % 2) == 1;
    }
    return s;
}

void checkSlotsEqual(const PluginState& a, const PluginState& b)
{
    for (std::size_t i = 0; i < a.slots.size(); ++i)
    {
        INFO("slot " << i);
        CHECK(a.slots[i].on == b.slots[i].on);
        CHECK(a.slots[i].source == b.slots[i].source);
        CHECK(a.slots[i].target == b.slots[i].target);
        CHECK(a.slots[i].amount == b.slots[i].amount); // exakt
        CHECK(a.slots[i].amountMod == b.slots[i].amountMod);
        CHECK(a.slots[i].bipolarSource == b.slots[i].bipolarSource);
    }
}

juce::ValueTree slotChild(juce::ValueTree& tree, int index)
{
    for (auto child : tree)
        if (child.hasType("Slot") && static_cast<int>(child["index"]) == index)
            return child;
    return {};
}

} // namespace

TEST_CASE("state round trip is exact", "[state]")
{
    const PluginState s = richState();
    REQUIRE(sanitize(s) == s); // der Testzustand ist bereits sauber

    SECTION("through the value tree")
    {
        const auto back = fromTree(toTree(s));
        REQUIRE(back.has_value());
        checkSlotsEqual(s, *back);
        CHECK(back->seed == s.seed);
        CHECK(back->randomSeedOnLoad == s.randomSeedOnLoad);
        CHECK(back->order == s.order);
        CHECK(back->bypass == s.bypass);
        CHECK(back->groupOn == s.groupOn);
        CHECK(back->groupNames == s.groupNames);
        CHECK(back->ccAssignments == s.ccAssignments);
        CHECK(*back == s);
    }
    SECTION("through XML text")
    {
        const auto xml = toTree(s).toXmlString();
        const auto back = fromTree(juce::ValueTree::fromXml(xml));
        REQUIRE(back.has_value());
        checkSlotsEqual(s, *back);
        CHECK(*back == s);
    }
    SECTION("defaults")
    {
        const auto back = fromTree(toTree(PluginState{}));
        REQUIRE(back.has_value());
        CHECK(*back == PluginState{});
    }
}

TEST_CASE("state with unknown future keys is read, unknown values fall back to defaults", "[state]")
{
    auto tree = toTree(richState());
    tree.setProperty("version", 99, nullptr);
    tree.setProperty("someFutureFeature", "xyz", nullptr);
    tree.appendChild(juce::ValueTree("FutureThing").setProperty("a", 1, nullptr), nullptr);
    auto slot5 = slotChild(tree, 5);
    REQUIRE(slot5.isValid());
    slot5.setProperty("futureCurve", 3, nullptr);
    slot5.setProperty("source", "banana", nullptr); // unlesbar -> None
    slot5.setProperty("amount", "not a number", nullptr);
    tree.removeProperty("seed", nullptr);            // fehlt -> Standard

    const auto back = fromTree(tree);
    REQUIRE(back.has_value());
    const PluginState d{};
    CHECK(back->seed == d.seed);
    CHECK(back->slots[5].source == Source::None);
    CHECK(back->slots[5].amount == 0.0f);
    CHECK(back->slots[5].target == richState().slots[5].target); // Rest des Slots bleibt
    CHECK(back->slots[6].source == richState().slots[6].source);
    CHECK(back->order == richState().order);
    CHECK(back->groupNames == richState().groupNames);
}

TEST_CASE("invalid fx order in state falls back to default", "[state]")
{
    for (const char* bogus : {"0,0,1,2", "5,1,2,3", "x", "0,1,2", "0,1,2,3,0", "-1,1,2,3", "", "3,2,1,0.5"})
    {
        INFO(bogus);
        auto tree = toTree(richState());
        auto fx = tree.getChildWithName("Fx");
        REQUIRE(fx.isValid());
        fx.setProperty("order", bogus, nullptr);
        const auto back = fromTree(tree);
        REQUIRE(back.has_value());
        CHECK(back->order == defaultFxOrder());
        CHECK(back->bypass == richState().bypass); // der Rest des Fx-Knotens gilt weiter
    }
    auto tree = toTree(richState());
    tree.getChildWithName("Fx").setProperty("order", "3,2,1,0", nullptr);
    const auto ok = fromTree(tree);
    REQUIRE(ok.has_value());
    CHECK(ok->order == FxOrder{FxBlock::Space, FxBlock::Delay, FxBlock::Texture, FxBlock::Filter});
}

TEST_CASE("hostile state values are hardened", "[state][hardening]")
{
    auto tree = toTree(richState());
    auto set = [&](int index, const char* key, const juce::var& v) {
        auto c = slotChild(tree, index);
        REQUIRE(c.isValid());
        c.setProperty(key, v, nullptr);
    };
    set(0, "amount", std::numeric_limits<double>::quiet_NaN());
    set(1, "amount", std::numeric_limits<double>::infinity());
    set(2, "amount", 5.0);
    set(3, "amount", -7.5);
    set(4, "source", 999);
    set(5, "source", -1);
    set(6, "target", -3);
    set(7, "target", 100000);
    set(8, "amountMod", 1000);
    set(9, "source", "1e99");
    // Slot-Knoten mit unsinnigem Index und massenhaft Kinder
    tree.appendChild(juce::ValueTree("Slot").setProperty("index", 99, nullptr).setProperty("on", true, nullptr), nullptr);
    tree.appendChild(juce::ValueTree("Slot").setProperty("index", -4, nullptr), nullptr);
    for (int i = 0; i < 2000; ++i)
        tree.appendChild(juce::ValueTree("Slot").setProperty("index", "junk", nullptr), nullptr);

    auto groups = tree.getChildWithName("Groups");
    REQUIRE(groups.isValid());
    juce::String huge;
    for (int i = 0; i < 10000; ++i)
        huge << "abcdefghij";
    for (auto g : groups)
    {
        const int index = g["index"];
        if (index == 0) g.setProperty("name", huge, nullptr);
        if (index == 1) g.setProperty("name", "", nullptr);
        if (index == 2) g.setProperty("name", "   \t\n ", nullptr);
        if (index == 3) g.setProperty("name", juce::String("ta") + juce::String::charToString(7) + "b", nullptr);
    }
    auto midi = tree.getChildWithName("Midi");
    REQUIRE(midi.isValid());
    midi.setProperty("cc1", 1, nullptr);   // Mod Wheel: nicht zuweisbar
    midi.setProperty("cc2", 200, nullptr);
    midi.setProperty("cc3", -5, nullptr);
    midi.setProperty("cc4", 74, nullptr);  // doppelt zu cc1 der Vorlage? (cc1 ist jetzt 1)
    midi.setProperty("cc5", 74, nullptr);  // Duplikat -> 0
    tree.setProperty("seed", "-1", nullptr);

    const auto back = fromTree(tree);
    REQUIRE(back.has_value());
    const auto& sl = back->slots;
    CHECK(sl[0].amount == 0.0f);
    CHECK(sl[1].amount == 0.0f);
    CHECK(sl[2].amount == 1.0f);
    CHECK(sl[3].amount == -1.0f);
    CHECK(sl[4].source == Source::None);
    CHECK(sl[5].source == Source::None);
    CHECK(sl[6].target == Target::Count);
    CHECK(sl[7].target == Target::Count);
    CHECK(sl[8].amountMod == Source::None);
    CHECK(sl[9].source == Source::None);
    for (const auto& slot : sl)
    {
        CHECK(std::isfinite(slot.amount));
        CHECK(slot.amount >= -1.0f);
        CHECK(slot.amount <= 1.0f);
    }
    CHECK(back->groupNames[0].length() == kMaxGroupNameLength);
    CHECK(back->groupNames[1] == "B");
    CHECK(back->groupNames[2] == "C");
    CHECK(back->groupNames[3] == "tab");
    CHECK(back->ccAssignments[0] == 0);
    CHECK(back->ccAssignments[1] == 0);
    CHECK(back->ccAssignments[2] == 0);
    CHECK(back->ccAssignments[3] == 74);
    CHECK(back->ccAssignments[4] == 0);
    for (int cc : back->ccAssignments)
        CHECK((cc == 0 || (cc >= 2 && cc <= 127)));
    CHECK(back->seed == PluginState{}.seed);
}

TEST_CASE("unusable or truncated state trees", "[state][hardening]")
{
    CHECK_FALSE(fromTree(juce::ValueTree()).has_value());
    CHECK_FALSE(fromTree(juce::ValueTree("SomethingElse")).has_value());

    // nur die Wurzel: alles Standard
    const auto bare = fromTree(juce::ValueTree(toTree(PluginState{}).getType()));
    REQUIRE(bare.has_value());
    CHECK(*bare == PluginState{});

    // abgeschnittener Baum: Slots und Gruppen fehlen teilweise
    auto tree = toTree(richState());
    for (int i = tree.getNumChildren() - 1; i >= 0; --i)
        if (tree.getChild(i).hasType("Slot") && static_cast<int>(tree.getChild(i)["index"]) >= 16)
            tree.removeChild(i, nullptr);
    tree.removeChild(tree.getChildWithName("Groups"), nullptr);
    const auto back = fromTree(tree);
    REQUIRE(back.has_value());
    for (std::size_t i = 0; i < 16; ++i)
        CHECK(back->slots[i].source == richState().slots[i].source);
    for (std::size_t i = 16; i < 32; ++i)
    {
        CHECK(back->slots[i].source == Source::None);
        CHECK(back->slots[i].target == Target::Count);
        CHECK_FALSE(back->slots[i].on);
    }
    CHECK(back->groupNames == PluginState{}.groupNames);
    CHECK(back->groupOn == PluginState{}.groupOn);

    // kaputtes XML: JUCEs Parser nimmt das offene Element als leere Wurzel -> Standardwerte
    const auto open = fromTree(juce::ValueTree::fromXml("<DubgedriftedState version=\"1\""));
    if (open.has_value())
        CHECK(*open == PluginState{});
    CHECK_FALSE(fromTree(juce::ValueTree::fromXml("<<<garbage")).has_value());
}

TEST_CASE("plugin state reaches the engine params", "[state]")
{
    const PluginState s = richState();
    EngineParams p;
    applyPluginState(s, p);
    CHECK(p.seed == s.seed);
    CHECK(p.order == s.order);
    CHECK(p.bypass == s.bypass);
    CHECK(p.groupOn == s.groupOn);
    CHECK(p.ccAssign == s.ccAssignments);
    for (std::size_t i = 0; i < 32; ++i)
    {
        CHECK(p.slots[i].source == s.slots[i].source);
        CHECK(p.slots[i].amount == s.slots[i].amount);
    }
}

TEST_CASE("state handoff never tears under concurrent publish and consume", "[state][threads]")
{
    struct Big
    {
        std::uint32_t generation = 0;
        PluginState state;
    };
    TripleBuffer<Big> buffer;
    std::atomic<bool> done{false};
    std::atomic<int> torn{0};
    std::atomic<int> consumed{0};
    constexpr std::uint32_t kPublishes = 20000;

    std::thread reader([&] {
        std::uint32_t last = 0;
        while (!done.load(std::memory_order_acquire) || consumed.load() == 0)
        {
            if (!buffer.consume())
                continue;
            const Big& b = buffer.readBuffer();
            consumed.fetch_add(1);
            const float expected = static_cast<float>(b.generation % 1000) / 1000.0f;
            bool ok = b.state.seed == b.generation && b.generation >= last;
            for (const auto& slot : b.state.slots)
                ok = ok && slot.amount == expected;
            for (int cc : b.state.ccAssignments)
                ok = ok && cc == static_cast<int>(b.generation % 128);
            if (!ok)
                torn.fetch_add(1);
            last = b.generation;
        }
    });

    for (std::uint32_t g = 1; g <= kPublishes; ++g)
    {
        Big& w = buffer.writeBuffer();
        w.generation = g;
        w.state.seed = g;
        for (auto& slot : w.state.slots)
            slot.amount = static_cast<float>(g % 1000) / 1000.0f;
        w.state.ccAssignments.fill(static_cast<int>(g % 128));
        w.state.groupNames[0] = juce::String(static_cast<int>(g)); // Heap-Daten nur auf der Schreiberseite
        buffer.publish();
    }
    done.store(true, std::memory_order_release);
    reader.join();

    CHECK(torn.load() == 0);
    CHECK(consumed.load() > 0);
    // der letzte Stand kommt an
    buffer.consume();
    CHECK(buffer.readBuffer().generation == kPublishes);
}
