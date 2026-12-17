// DubgedriftedProcessor: MIDI, Host-Zeit, Zustand, Threads.
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ParameterLayout.h"
#include "plugin/presets/BankFormat.h"
#include "tests/plugin/PluginTestUtil.h"

using namespace dd;
using ddtest::FakePlayHead;
using ddtest::Rendered;
using ddtest::setParam;

namespace {

constexpr double kSr = 48000.0;
constexpr int kBlock = 512;

struct Fixture
{
    juce::ScopedJuceInitialiser_GUI gui;
};

void prepare(DubgedriftedProcessor& p, int block = kBlock)
{
    p.setRateAndBufferSizeDetails(kSr, block);
    p.prepareToPlay(kSr, block);
}

// Rendert einen Block; events(midi, blockIndex) füllt den MidiBuffer.
void renderBlocks(DubgedriftedProcessor& p, Rendered& out, int blocks,
                  const std::function<void(juce::MidiBuffer&, int)>& events = {}, int block = kBlock)
{
    juce::AudioBuffer<float> buf(2, block);
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (events)
            events(midi, b);
        buf.clear();
        p.processBlock(buf, midi);
        out.append(buf);
    }
}

void allOscMidi(DubgedriftedProcessor& p)
{
    for (int i = 1; i <= 4; ++i)
        setParam(p.parameters(), "dd.osc" + juce::String(i) + ".mode", 1.0f); // MIDI
}

juce::MemoryBlock stateOf(DubgedriftedProcessor& p)
{
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    return mb;
}

// Ein Klang mit Modulation, Seed, Reihenfolge, Bypass und CCs.
PluginState soundState()
{
    PluginState s;
    s.seed = 4242;
    s.order = {FxBlock::Delay, FxBlock::Filter, FxBlock::Space, FxBlock::Texture};
    s.bypass = {false, true, false, true};
    s.ccAssignments = {74, 0, 0, 0, 0, 0, 0, 0};
    auto& a = s.slots[0];
    a = {true, Source::Drift1, Target::Osc1Pitch, 0.0f, Source::None, false};
    auto& b = s.slots[9];
    b = {true, Source::Random1, Target::FilterCutoff, -0.6f, Source::None, true};
    auto& c = s.slots[10];
    c = {true, Source::Cc1, Target::Osc2Level, 0.5f, Source::None, false};
    return s;
}

void soundParams(DubgedriftedProcessor& p)
{
    auto& a = p.parameters();
    setParam(a, "dd.osc1.mode", 1.0f);
    setParam(a, "dd.osc2.wave", 0.0f);
    setParam(a, "dd.filter.cutoff", 3000.0f);
    setParam(a, "dd.delay.mix", 0.5f);
    setParam(a, "dd.reverb.mix", 0.4f);
    setParam(a, "dd.drift1.rate", 5.0f);
    setParam(a, slotAmountId(0), 0.4f);
}

void notePattern(juce::MidiBuffer& m, int block)
{
    if (block == 0)
        m.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 17);
    if (block == 3)
        m.addEvent(juce::MidiMessage::controllerEvent(1, 74, 100), 300);
    if (block == 6)
        m.addEvent(juce::MidiMessage::noteOff(1, 60, 0.5f), 5);
}

bool sameAudio(const Rendered& a, const Rendered& b)
{
    return a.l.size() == b.l.size() && a.l == b.l && a.r == b.r;
}

} // namespace

TEST_CASE("processor renders audio for a note-on in the midi buffer", "[processor]")
{
    Fixture fx;
    DubgedriftedProcessor quiet, played;
    for (auto* p : {&quiet, &played})
    {
        allOscMidi(*p);
        prepare(*p);
    }
    Rendered silence, sound;
    renderBlocks(quiet, silence, 8);
    renderBlocks(played, sound, 8, [](juce::MidiBuffer& m, int b) {
        if (b == 0)
            m.addEvent(juce::MidiMessage::noteOn(1, 57, 0.9f), 100);
    });
    CHECK(sound.allFinite());
    CHECK(silence.rms() < 1e-4);
    CHECK(sound.rms() > 0.01);
    // vor dem Note-On (Sample 100) ist es still
    for (int i = 0; i < 100; ++i)
        CHECK(std::abs(sound.l[static_cast<std::size_t>(i)]) < 1e-4f);
}

TEST_CASE("processor without playhead info does not crash", "[processor][hardening]")
{
    Fixture fx;
    FakePlayHead ph;
    juce::AudioPlayHead::PositionInfo partial;
    partial.setBpm(120.0); // nur Tempo, keine Position
    juce::AudioPlayHead::PositionInfo nan;
    nan.setBpm(std::numeric_limits<double>::quiet_NaN());
    nan.setPpqPosition(std::numeric_limits<double>::infinity());
    nan.setTimeInSeconds(std::numeric_limits<double>::quiet_NaN());
    nan.setIsPlaying(true);

    for (int variant = 0; variant < 4; ++variant)
    {
        INFO("variant " << variant);
        DubgedriftedProcessor p;
        setParam(p.parameters(), "dd.lfo1.hostLock", 1.0f);
        setParam(p.parameters(), "dd.lfo1.sync", 1.0f);
        if (variant == 0)
            p.setPlayHead(nullptr);
        else
        {
            ph.position = variant == 1 ? juce::Optional<juce::AudioPlayHead::PositionInfo>{}
                        : variant == 2 ? juce::Optional<juce::AudioPlayHead::PositionInfo>{partial}
                                       : juce::Optional<juce::AudioPlayHead::PositionInfo>{nan};
            p.setPlayHead(&ph);
        }
        prepare(p);
        Rendered out;
        renderBlocks(p, out, 6, [](juce::MidiBuffer& m, int b) {
            if (b == 1)
                m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 10);
        });
        CHECK(out.allFinite());
        CHECK(out.rms() > 0.001); // AUTO-Oszillatoren klingen trotzdem
        p.setPlayHead(nullptr);
    }
}

TEST_CASE("midi events at sample offsets are sample accurate", "[processor][midi]")
{
    Fixture fx;
    // Host-gelockter LFO auf die Tonhöhe: das Ergebnis hängt von der fortgeschriebenen Host-Zeit ab.
    auto setup = [](DubgedriftedProcessor& p) {
        auto& a = p.parameters();
        setParam(a, "dd.osc1.mode", 1.0f);
        setParam(a, "dd.lfo1.hostLock", 1.0f);
        setParam(a, "dd.lfo1.sync", 1.0f);
        setParam(a, "dd.lfo1.division", 0.0f); // 1/32: schnell
        setParam(a, slotAmountId(0), 0.3f);
        PluginState s;
        s.ccAssignments[0] = 74;
        s.slots[0] = {true, Source::Lfo1, Target::Osc2Pitch, 0.0f, Source::None, false};
        s.slots[9] = {true, Source::Cc1, Target::FilterCutoff, -0.8f, Source::None, false};
        s.slots[10] = {true, Source::PitchBend, Target::Osc1Pitch, 0.2f, Source::None, false};
        s.slots[11] = {true, Source::Aftertouch, Target::Osc3Level, -0.5f, Source::None, false};
        p.setPluginState(s);
        prepare(p);
    };
    // Ereignisse im Block 1 (Offsets) und Block 2
    struct Ev { int block, offset; juce::MidiMessage msg; };
    const std::vector<Ev> events = {
        {1, 100, juce::MidiMessage::noteOn(1, 62, 0.7f)},
        {1, 200, juce::MidiMessage::controllerEvent(1, 74, 90)},
        {1, 300, juce::MidiMessage::pitchWheel(1, 12000)},
        {1, 333, juce::MidiMessage::channelPressureChange(1, 80)},
        {1, 400, juce::MidiMessage::noteOff(1, 62, 0.2f)},
        {2, 7, juce::MidiMessage::noteOn(1, 65, 0.5f)},
        {2, 7, juce::MidiMessage::noteOn(1, 69, 0.5f)},
        {2, 511, juce::MidiMessage::allNotesOff(1)},
    };
    constexpr int kBlocks = 5;
    const long long start = 96000;

    DubgedriftedProcessor whole, split, frozen;
    FakePlayHead phWhole, phSplit, phFrozen;
    whole.setPlayHead(&phWhole);
    split.setPlayHead(&phSplit);
    frozen.setPlayHead(&phFrozen);
    setup(whole);
    setup(split);
    setup(frozen);

    Rendered a, b, c;
    juce::AudioBuffer<float> buf(2, kBlock);
    for (int blk = 0; blk < kBlocks; ++blk)
    {
        const long long blockStart = start + static_cast<long long>(blk) * kBlock;
        // ganzer Block, Ereignisse an ihren Offsets
        juce::MidiBuffer midi;
        for (const auto& e : events)
            if (e.block == blk)
                midi.addEvent(e.msg, e.offset);
        phWhole.playingAt(blockStart, kSr, 120.0);
        buf.clear();
        whole.processBlock(buf, midi);
        a.append(buf);

        // von Hand an den Offsets geteilt, jedes Ereignis am Anfang seines Teilblocks
        std::vector<int> cuts = {0};
        for (const auto& e : events)
            if (e.block == blk && e.offset != cuts.back())
                cuts.push_back(e.offset);
        cuts.push_back(kBlock);
        for (std::size_t k = 0; k + 1 < cuts.size(); ++k)
        {
            const int from = cuts[k], len = cuts[k + 1] - cuts[k];
            juce::MidiBuffer part;
            for (const auto& e : events)
                if (e.block == blk && e.offset == from)
                    part.addEvent(e.msg, 0);
            juce::AudioBuffer<float> piece(2, len);
            piece.clear();
            phSplit.playingAt(blockStart + from, kSr, 120.0);
            split.processBlock(piece, part);
            b.append(piece);
            // Gegenprobe: dieselben Teilblöcke mit eingefrorener Host-Zeit (Blockanfang)
            juce::MidiBuffer part2 = part;
            juce::AudioBuffer<float> piece2(2, len);
            piece2.clear();
            phFrozen.playingAt(blockStart, kSr, 120.0);
            frozen.processBlock(piece2, part2);
            c.append(piece2);
        }
    }
    REQUIRE(a.allFinite());
    CHECK(a.rms() > 0.001);
    CHECK(sameAudio(a, b));
    CHECK_FALSE(sameAudio(a, c)); // die Host-Zeit wirkt (sonst wäre der Test blind)
    for (auto* p : {&whole, &split, &frozen})
        p->setPlayHead(nullptr);
}

TEST_CASE("all notes off cc releases held notes", "[processor][midi]")
{
    Fixture fx;
    auto run = [](bool sendAllOff) {
        DubgedriftedProcessor p;
        allOscMidi(p);
        setParam(p.parameters(), "dd.delay.mix", 0.0f);
        setParam(p.parameters(), "dd.reverb.mix", 0.0f);
        prepare(p);
        Rendered head, tail;
        renderBlocks(p, head, 10, [&](juce::MidiBuffer& m, int b) {
            if (b == 0)
                m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            if (b == 9 && sendAllOff)
                m.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        });
        renderBlocks(p, tail, 100); // gut eine Sekunde
        Rendered last;
        last.l.assign(tail.l.end() - 4800, tail.l.end());
        last.r.assign(tail.r.end() - 4800, tail.r.end());
        return last.rms();
    };
    CHECK(run(false) > 0.01);
    CHECK(run(true) < 1e-4);
}

TEST_CASE("bypassed block with a note off does not leave a hanging note", "[processor][midi][bypass]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    allOscMidi(p);
    setParam(p.parameters(), "dd.delay.mix", 0.0f);
    setParam(p.parameters(), "dd.reverb.mix", 0.0f);
    p.setPlayHead(nullptr);
    prepare(p);

    Rendered before;
    renderBlocks(p, before, 4, [](juce::MidiBuffer& m, int b) {
        if (b == 0)
            m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    });
    REQUIRE(before.rms() > 0.01); // die Note klingt

    // Host-Bypass: der Block mit dem Note-Off geht an processBlockBypassed
    juce::AudioBuffer<float> buf(2, kBlock);
    for (int b = 0; b < 3; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 1)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60, 0.5f), 100);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < kBlock; ++i)
                buf.setSample(ch, i, 0.5f); // Müll im Puffer: der Bypass muss exakt still sein
        p.processBlockBypassed(buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < kBlock; ++i)
                REQUIRE(buf.getSample(ch, i) == 0.0f);
    }

    // wieder aktiv: nach der Release-Zeit (0,3 s) still
    Rendered after;
    renderBlocks(p, after, 200); // gut 2 s
    // die Engine stand im Bypass still: das Release der freigegebenen Note klingt erst jetzt aus
    Rendered first;
    first.l.assign(after.l.begin(), after.l.begin() + kBlock);
    first.r.assign(after.r.begin(), after.r.begin() + kBlock);
    CHECK(first.rms() > 0.001);
    CHECK(first.rms() < before.rms() * 2.0); // kein Sprung über den Pegel vor dem Bypass
    Rendered last;
    last.l.assign(after.l.end() - 4800, after.l.end());
    last.r.assign(after.r.end() - 4800, after.r.end());
    CHECK(last.allFinite());
    CHECK(last.rms() < std::pow(10.0, -90.0 / 20.0)); // unter -90 dBFS
}

TEST_CASE("state round trip through the processor reproduces identical audio", "[processor][state]")
{
    Fixture fx;
    DubgedriftedProcessor a;
    soundParams(a);
    a.setPluginState(soundState());
    prepare(a);
    Rendered ra;
    renderBlocks(a, ra, 24, notePattern);
    REQUIRE(ra.rms() > 0.001);
    const auto blob = stateOf(a);

    SECTION("state loaded before prepare")
    {
        DubgedriftedProcessor b;
        b.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        prepare(b);
        Rendered rb;
        renderBlocks(b, rb, 24, notePattern);
        CHECK(sameAudio(ra, rb));
        CHECK(b.getPluginState() == a.getPluginState());
    }
    SECTION("state loaded into a running processor (reseed, bypass and order without crossfade)")
    {
        DubgedriftedProcessor c;
        prepare(c);
        Rendered warmup;
        renderBlocks(c, warmup, 5, [](juce::MidiBuffer& m, int blk) {
            if (blk == 1)
                m.addEvent(juce::MidiMessage::noteOn(1, 50, 1.0f), 3);
        });
        c.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        Rendered rc;
        renderBlocks(c, rc, 24, notePattern);
        CHECK(sameAudio(ra, rc));
        CHECK(c.engineForTest().seed() == 4242u);
    }
    SECTION("state saved again is identical")
    {
        DubgedriftedProcessor d;
        d.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        const auto again = stateOf(d);
        const auto text = [](const juce::MemoryBlock& m) {
            auto x = juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
            return x != nullptr ? x->toString() : juce::String();
        };
        const juce::String s1 = text(blob), s2 = text(again);
        int at = 0;
        while (at < s1.length() && at < s2.length() && s1[at] == s2[at])
            ++at;
        INFO("first difference at " << at << ": '" << s1.substring(at - 80, at + 80) << "' vs '"
                                    << s2.substring(at - 80, at + 80) << "'");
        CHECK(s1 == s2);
    }
}

TEST_CASE("setStateInformation with garbage does not crash and keeps the old state", "[processor][state][hardening]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    soundParams(p);
    p.setPluginState(soundState());
    const auto before = stateOf(p);
    const auto stateBefore = p.getPluginState();

    std::vector<juce::MemoryBlock> garbage;
    garbage.emplace_back(); // leer
    {
        juce::MemoryBlock m(4096);
        juce::Random r(7);
        for (std::size_t i = 0; i < m.getSize(); ++i)
            static_cast<char*>(m.getData())[i] = static_cast<char>(r.nextInt(256));
        garbage.push_back(m);
    }
    garbage.emplace_back(before.getData(), before.getSize() / 2); // abgeschnitten
    {
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary(juce::XmlElement("NotOurState"), m);
        garbage.push_back(m);
    }
    {
        juce::MemoryBlock m;
        const char text[] = "<?xml version=\"1.0\"?><Dubgedrifted version=";
        m.append(text, sizeof(text));
        garbage.push_back(m);
    }
    for (const auto& g : garbage)
    {
        p.setStateInformation(g.getData(), static_cast<int>(g.getSize()));
        CHECK((stateOf(p) == before));
        CHECK(p.getPluginState() == stateBefore);
    }
    p.setStateInformation(nullptr, 0);
    p.setStateInformation(nullptr, 100);
    CHECK(stateOf(p) == before);

    prepare(p);
    Rendered out;
    renderBlocks(p, out, 4);
    CHECK(out.allFinite());
}

TEST_CASE("hostile values inside a well-formed state are sanitised", "[processor][state][hardening]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    const auto blob = stateOf(p);
    auto xml = juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize()));
    REQUIRE(xml != nullptr);
    auto tree = juce::ValueTree::fromXml(*xml);
    bool found = false;
    for (auto child : tree)
        for (auto param : child)
            if (param["id"].toString() == "dd.filter.cutoff")
            {
                param.setProperty("value", "nan", nullptr);
                found = true;
            }
            else if (param["id"].toString() == "dd.output.volume")
                param.setProperty("value", 1.0e30, nullptr);
    REQUIRE(found);
    tree.appendChild(juce::ValueTree("FromTheFuture").setProperty("x", 1, nullptr), nullptr);
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), mb);

    setParam(p.parameters(), "dd.filter.cutoff", 500.0f);
    p.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
    const auto params = buildEngineParams(p.parameters(), p.getPluginState());
    CHECK(params.filter.cutoffHz == 20000.0f); // unlesbar -> Standard
    CHECK(params.output.volumeDb == 12.0f);    // geklemmt
    prepare(p);
    Rendered out;
    renderBlocks(p, out, 4);
    CHECK(out.allFinite());
}

TEST_CASE("host state restore keeps the stored seed even in random seed mode", "[processor][state]")
{
    Fixture fx;
    DubgedriftedProcessor src;
    PluginState s;
    s.seed = 5;
    s.randomSeedOnLoad = true;
    src.setPluginState(s);
    const auto blob = stateOf(src);

    DubgedriftedProcessor p;
    prepare(p);
    p.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto loaded = p.getPluginState();
    CHECK(loaded.randomSeedOnLoad);
    CHECK(loaded.seed == 5u); // Projekt neu geoeffnet, Spur dupliziert, Undo: derselbe Seed (R20)
    Rendered out;
    renderBlocks(p, out, 1);
    CHECK(p.engineForTest().seed() == 5u);

    // und ein zweites Wiederherstellen aus dem gespeicherten Zustand bleibt dabei
    DubgedriftedProcessor q;
    const auto saved = stateOf(p);
    q.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(q.getPluginState().seed == 5u);
}

TEST_CASE("loading a preset in random seed mode draws a new seed, otherwise keeps the preset seed", "[processor][state]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    prepare(p);

    Preset random;
    random.name = "Random";
    random.state.seed = 5;
    random.state.randomSeedOnLoad = true;
    p.loadPreset(random, "User");
    const std::uint32_t first = p.getPluginState().seed;
    CHECK(first != 5u);
    p.loadPreset(random, "User");
    CHECK(p.getPluginState().seed != first); // jedes Laden zieht neu (2^-32 Zufallstreffer vernachlaessigt)

    Preset fixed;
    fixed.name = "Fixed";
    fixed.state.seed = 77;
    p.loadPreset(fixed, "User");
    CHECK(p.getPluginState().seed == 77u);
}

TEST_CASE("meter snapshot is readable concurrently", "[processor][threads]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    setParam(p.parameters(), "dd.lfo1.rate", 20.0f);
    prepare(p, 128);
    std::atomic<bool> done{false};
    std::atomic<int> bad{0}, reads{0}, nonZero{0};
    std::thread ui([&] {
        while (!done.load())
        {
            const auto m = p.meterSnapshot();
            reads.fetch_add(1);
            for (float v : m.lfo)
            {
                if (!std::isfinite(v) || std::abs(v) > 1.0f)
                    bad.fetch_add(1);
                if (v != 0.0f)
                    nonZero.fetch_add(1);
            }
            if (!std::isfinite(m.envelope) || m.envelope < 0.0f || m.envelope > 1.0f)
                bad.fetch_add(1);
        }
    });
    Rendered out;
    renderBlocks(p, out, 400, {}, 128);
    done.store(true);
    ui.join();
    CHECK(bad.load() == 0);
    CHECK(reads.load() > 0);
    const auto m = p.meterSnapshot();
    CHECK(m.lfo[0] == p.engineForTest().meter().lfo[0]);
    CHECK(m.envelope == p.engineForTest().meter().envelope);
}

TEST_CASE("learn request from another thread is consumed in processBlock and assigns the cc", "[processor][midi]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    PluginState s;
    s.ccAssignments[5] = 74;
    p.setPluginState(s);
    prepare(p);

    std::thread ui([&] { p.requestLearn(3); });
    ui.join();
    CHECK(p.engineForTest().ccAssignment(3) == 0);

    Rendered out;
    renderBlocks(p, out, 2, [](juce::MidiBuffer& m, int b) {
        if (b == 0)
        {
            m.addEvent(juce::MidiMessage::controllerEvent(1, 1, 64), 10);  // Mod Wheel: nicht lernbar
            m.addEvent(juce::MidiMessage::controllerEvent(1, 74, 64), 20); // wird gelernt
        }
    });
    CHECK(p.engineForTest().ccAssignment(3) == 74);
    CHECK(p.engineForTest().ccAssignment(5) == 0); // der CC ist gewandert
    const auto learned = p.getPluginState();
    CHECK(learned.ccAssignments[3] == 74);
    CHECK(learned.ccAssignments[5] == 0);

    // gespeichert und nach erneutem prepare weiter gültig
    prepare(p);
    renderBlocks(p, out, 1);
    CHECK(p.engineForTest().ccAssignment(3) == 74);
    DubgedriftedProcessor q;
    const auto blob = stateOf(p);
    q.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(q.getPluginState().ccAssignments[3] == 74);

    // ungültige Slots werden ignoriert
    p.requestLearn(-1);
    p.requestLearn(8);
    renderBlocks(p, out, 1);
    for (int slot = 0; slot < 8; ++slot)
        CHECK_FALSE(p.engineForTest().isCcLearning(slot));
}

TEST_CASE("cc assignments are reapplied after prepareToPlay", "[processor][midi]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    PluginState s;
    s.ccAssignments = {74, 0, 21, 0, 0, 0, 0, 7};
    p.setPluginState(s);
    for (int round = 0; round < 3; ++round)
    {
        prepare(p, 256 + round * 64);
        CHECK(p.engineForTest().ccAssignment(0) == 74);
        CHECK(p.engineForTest().ccAssignment(2) == 21);
        CHECK(p.engineForTest().ccAssignment(7) == 7);
        Rendered out;
        renderBlocks(p, out, 1);
    }
}

TEST_CASE("plugin state edits on one thread while processBlock runs on another", "[processor][threads]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    prepare(p, 64);
    std::atomic<bool> done{false};
    std::atomic<int> blocks{0};
    std::thread audio([&] {
        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer midi;
        while (!done.load() || blocks.load() < 10)
        {
            buf.clear();
            p.processBlock(buf, midi);
            blocks.fetch_add(1);
        }
    });
    PluginState s;
    for (int k = 0; k < 500; ++k)
    {
        for (auto& slot : s.slots)
            slot.amount = static_cast<float>(k % 100) / 100.0f;
        s.groupNames[1] = "G" + juce::String(k);
        s.bypass[static_cast<std::size_t>(k % 4)] = (k % 3) == 0;
        p.setPluginState(s);
    }
    done.store(true);
    audio.join();
    juce::AudioBuffer<float> buf(2, 64);
    juce::MidiBuffer midi;
    p.processBlock(buf, midi);
    CHECK(p.audioStateForTest() == p.getPluginState());
    CHECK(p.getPluginState().groupNames[1] == "G499");
}

// Messung (versteckt, läuft nicht in ctest): Kosten von Engine::reseed und des Parameter-Lesens pro Block.
// Aufruf: dd_plugin_tests "[.benchmark]"
TEST_CASE("cost of reseed and per-block parameter reading", "[.benchmark]")
{
    Fixture fx;
    for (double sr : {48000.0, 96000.0, 192000.0})
    {
        DubgedriftedProcessor p;
        p.setRateAndBufferSizeDetails(sr, 256);
        p.prepareToPlay(sr, 256);
        Rendered out;
        renderBlocks(p, out, 4, {}, 256);
        Engine e;
        e.prepare(sr, 256);
        constexpr int kRuns = 20;
        const auto t0 = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < kRuns; ++i)
            e.reseed(static_cast<std::uint32_t>(i + 2));
        const auto t1 = juce::Time::getHighResolutionTicks();
        const double reseedMs = juce::Time::highResolutionTicksToSeconds(t1 - t0) * 1000.0 / kRuns;

        // Parameter lesen + setParams pro Block (ohne Rendern)
        PluginState s;
        EngineParams params;
        ParamCache cache(p.parameters());
        constexpr int kBlocks = 20000;
        const auto t2 = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < kBlocks; ++i)
        {
            applyPluginState(s, params);
            cache.read(params);
            e.setParams(params);
        }
        const auto t3 = juce::Time::getHighResolutionTicks();
        const double perBlockUs = juce::Time::highResolutionTicksToSeconds(t3 - t2) * 1.0e6 / kBlocks;
        const double blockMs = 256.0 / sr * 1000.0;
        WARN("sr " << sr << ": reseed " << reseedMs << " ms (block of 256 = " << blockMs << " ms), params+setParams "
                   << perBlockUs << " us per block");
    }
}

TEST_CASE("processor supports only a stereo output without input", "[processor]")
{
    Fixture fx;
    DubgedriftedProcessor p;
    juce::AudioProcessor::BusesLayout stereo;
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(p.checkBusesLayoutSupported(stereo));
    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    CHECK_FALSE(p.checkBusesLayoutSupported(mono));
    CHECK(p.acceptsMidi());
    CHECK(p.getProgramName(0).isNotEmpty());
}

TEST_CASE("processor reports an infinite tail", "[processor]")
{
    // Freeze hält den Hall unendlich, das Delay-Feedback reicht bis 110 %: jede endliche Angabe
    // erlaubt dem Host, eine klingende Fahne abzuschneiden. JUCE meldet inf als kInfiniteTail.
    Fixture fx;
    DubgedriftedProcessor p;
    const double tail = p.getTailLengthSeconds();
    CHECK(std::isinf(tail));
    CHECK(tail > 0.0);
}
