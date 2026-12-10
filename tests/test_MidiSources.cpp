#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <limits>
#include "engine/MidiSources.h"

namespace {
constexpr double kSr = 48000.0;

dd::SourceValues get(const dd::MidiSources& m)
{
    dd::SourceValues v{};
    m.fill(v);
    return v;
}
float at(const dd::SourceValues& v, dd::Source s) { return v[static_cast<std::size_t>(s)]; }
// Laesst die Glaettung sicher einschwingen.
void settle(dd::MidiSources& m) { m.process(48000); }
} // namespace

TEST_CASE("learn takes the next cc and ends learning")
{
    dd::MidiSources m;
    m.prepare(kSr);
    m.startLearn(2);
    REQUIRE(m.isLearning(2));
    m.onCc(74, 0.5f);
    REQUIRE_FALSE(m.isLearning(2));
    settle(m);
    REQUIRE_THAT(at(get(m), dd::Source::Cc3), Catch::Matchers::WithinAbs(0.5, 1e-4));
    // Ein weiterer CC aendert die Zuweisung nicht mehr.
    m.onCc(75, 1.0f);
    m.onCc(74, 0.25f);
    settle(m);
    REQUIRE_THAT(at(get(m), dd::Source::Cc3), Catch::Matchers::WithinAbs(0.25, 1e-4));
    // CC 1 beendet Learn nicht und wird nicht gelernt.
    m.startLearn(0);
    m.onCc(1, 0.9f);
    REQUIRE(m.isLearning(0));
}

TEST_CASE("cc 1 feeds mod wheel not a cc slot")
{
    dd::MidiSources m;
    m.prepare(kSr);
    m.setCcAssignment(0, 1); // CC 1 ist fuer Slots nicht zulaessig
    m.onCc(1, 0.8f);
    settle(m);
    const auto v = get(m);
    REQUIRE_THAT(at(v, dd::Source::ModWheel), Catch::Matchers::WithinAbs(0.8, 1e-4));
    for (int s = static_cast<int>(dd::Source::Cc1); s <= static_cast<int>(dd::Source::Cc8); ++s)
        REQUIRE(v[static_cast<std::size_t>(s)] == 0.0f);
}

TEST_CASE("values are smoothed over about 10 ms")
{
    dd::MidiSources m;
    m.prepare(kSr);
    m.setCcAssignment(0, 20);
    m.onCc(20, 1.0f);
    m.process(10);
    REQUIRE(at(get(m), dd::Source::Cc1) < 0.5f);
    m.process(470); // gesamt 480 Samples = 10 ms
    REQUIRE(at(get(m), dd::Source::Cc1) > 0.95f);
}

TEST_CASE("smoothing does not depend on block size")
{
    // Gleiche 300 Samples in einem Block, in 1er-Schritten und in krummen Bloecken:
    // der Zustand muss (bis auf Rundung) identisch sein.
    auto run = [](const int* blocks, int count) {
        dd::MidiSources m;
        m.prepare(kSr);
        m.setCcAssignment(3, 40);
        m.onCc(40, 0.9f);
        m.onCc(1, 0.4f);
        m.onPitchBend(-0.7f);
        m.onAftertouch(0.6f);
        for (int i = 0; i < count; ++i)
            m.process(blocks[i]);
        return get(m);
    };
    const int whole[] = {300};
    int ones[300];
    for (int& x : ones)
        x = 1;
    const int odd[] = {7, 64, 1, 128, 3, 97};
    REQUIRE(7 + 64 + 1 + 128 + 3 + 97 == 300);
    const auto a = run(whole, 1);
    const auto b = run(ones, 300);
    const auto c = run(odd, 6);
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        REQUIRE_THAT(b[i], Catch::Matchers::WithinAbs(a[i], 1e-6));
        REQUIRE_THAT(c[i], Catch::Matchers::WithinAbs(a[i], 1e-6));
    }
}

TEST_CASE("velocity is the value of the last note on")
{
    dd::MidiSources m;
    m.prepare(kSr);
    m.onNoteOn(60, 0.3f);
    m.onNoteOn(72, 0.8f);
    auto v = get(m);
    REQUIRE_THAT(at(v, dd::Source::Velocity), Catch::Matchers::WithinAbs(0.8, 1e-6));
    REQUIRE_THAT(at(v, dd::Source::Note), Catch::Matchers::WithinAbs(72.0 / 127.0, 1e-6));
    m.onNoteOff(72, 0.45f);
    v = get(m);
    REQUIRE_THAT(at(v, dd::Source::ReleaseVelocity), Catch::Matchers::WithinAbs(0.45, 1e-6));
    REQUIRE_THAT(at(v, dd::Source::Velocity), Catch::Matchers::WithinAbs(0.8, 1e-6));
}

TEST_CASE("unassigned cc is ignored")
{
    dd::MidiSources m;
    m.prepare(kSr);
    m.setCcAssignment(0, 20);
    m.onCc(21, 1.0f);
    m.onCc(-5, 1.0f);
    m.onCc(500, 1.0f);
    settle(m);
    const auto v = get(m);
    for (int s = static_cast<int>(dd::Source::Cc1); s <= static_cast<int>(dd::Source::Cc8); ++s)
        REQUIRE(v[static_cast<std::size_t>(s)] == 0.0f);
}

TEST_CASE("learn of an already used cc moves the assignment")
{
    dd::MidiSources m;
    m.prepare(kSr);
    m.setCcAssignment(0, 30);
    m.startLearn(5);
    m.onCc(30, 0.7f);
    settle(m);
    auto v = get(m);
    REQUIRE_THAT(at(v, dd::Source::Cc6), Catch::Matchers::WithinAbs(0.7, 1e-4));
    REQUIRE(at(v, dd::Source::Cc1) == 0.0f);
    m.onCc(30, 0.2f);
    settle(m);
    v = get(m);
    REQUIRE_THAT(at(v, dd::Source::Cc6), Catch::Matchers::WithinAbs(0.2, 1e-4));
    REQUIRE(at(v, dd::Source::Cc1) == 0.0f);
}

TEST_CASE("midi sources clamp inputs and leave other sources untouched")
{
    dd::MidiSources m;
    m.prepare(kSr);
    m.onAftertouch(5.0f);
    m.onPitchBend(-9.0f);
    m.onNoteOn(60, 2.0f);
    m.onNoteOn(61, std::numeric_limits<float>::quiet_NaN()); // ignoriert
    settle(m);
    dd::SourceValues v{};
    v.fill(0.123f);
    m.fill(v);
    REQUIRE_THAT(at(v, dd::Source::Aftertouch), Catch::Matchers::WithinAbs(1.0, 1e-4));
    REQUIRE_THAT(at(v, dd::Source::PitchBend), Catch::Matchers::WithinAbs(-1.0, 1e-4));
    REQUIRE(at(v, dd::Source::Velocity) == 1.0f);
    REQUIRE_THAT(at(v, dd::Source::Note), Catch::Matchers::WithinAbs(60.0 / 127.0, 1e-6));
    REQUIRE(at(v, dd::Source::Lfo1) == 0.123f);
    REQUIRE(at(v, dd::Source::Envelope) == 0.123f);
}
