#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include "engine/ModMatrix.h"

using namespace dd;
using Catch::Matchers::WithinAbs;

namespace {
SourceValues zeroSources()
{
    SourceValues s;
    s.fill(0.0f);
    return s;
}
ModSlot makeSlot(Source src, Target tgt, float amount)
{
    ModSlot s;
    s.on = true;
    s.source = src;
    s.target = tgt;
    s.amount = amount;
    return s;
}
constexpr int idx(Source s) { return static_cast<int>(s); }
constexpr int idx(Target t) { return static_cast<int>(t); }
} // namespace

TEST_CASE("empty matrix leaves all targets at zero")
{
    ModMatrix m;
    auto src = zeroSources();
    src[idx(Source::Velocity)] = 1.0f;
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    for (float v : out)
        REQUIRE(v == 0.0f);
}

TEST_CASE("one slot adds source times amount")
{
    ModMatrix m;
    m.setSlot(0, makeSlot(Source::Velocity, Target::FilterCutoff, 0.5f));
    auto src = zeroSources();
    src[idx(Source::Velocity)] = 0.8f;
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::FilterCutoff)], WithinAbs(0.4f, 1e-6));
    REQUIRE(out[idx(Target::FilterResonance)] == 0.0f);
}

TEST_CASE("two slots on one target sum")
{
    ModMatrix m;
    m.setSlot(0, makeSlot(Source::Velocity, Target::FilterCutoff, 0.5f));
    m.setSlot(5, makeSlot(Source::Lfo1, Target::FilterCutoff, 0.25f));
    auto src = zeroSources();
    src[idx(Source::Velocity)] = 1.0f;
    src[idx(Source::Lfo1)] = -1.0f;
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::FilterCutoff)], WithinAbs(0.25f, 1e-6));
}

TEST_CASE("amount of -1 inverts")
{
    ModMatrix m;
    m.setSlot(0, makeSlot(Source::ModWheel, Target::OutputVolume, -1.0f));
    auto src = zeroSources();
    src[idx(Source::ModWheel)] = 0.7f;
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::OutputVolume)], WithinAbs(-0.7f, 1e-6));
}

TEST_CASE("disabled slot and disabled group contribute nothing")
{
    ModMatrix m;
    ModSlot off = makeSlot(Source::Velocity, Target::FilterCutoff, 1.0f);
    off.on = false;
    m.setSlot(0, off);
    m.setSlot(9, makeSlot(Source::Velocity, Target::FilterDrive, 1.0f)); // Gruppe 1
    auto src = zeroSources();
    src[idx(Source::Velocity)] = 1.0f;
    TargetValues out;

    out.fill(0.0f);
    m.setGroupEnabled(1, false);
    m.evaluate(src, out);
    REQUIRE(out[idx(Target::FilterCutoff)] == 0.0f);
    REQUIRE(out[idx(Target::FilterDrive)] == 0.0f);

    out.fill(0.0f);
    m.setGroupEnabled(1, true);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::FilterDrive)], WithinAbs(1.0f, 1e-6));
}

TEST_CASE("amount mod scales the routing")
{
    ModMatrix m;
    ModSlot s = makeSlot(Source::Velocity, Target::FilterCutoff, 1.0f);
    s.amountMod = Source::ModWheel;
    m.setSlot(0, s);
    auto src = zeroSources();
    src[idx(Source::Velocity)] = 1.0f;
    TargetValues out;

    for (auto [wheel, expected] : {std::pair{0.0f, 0.0f}, std::pair{0.5f, 0.5f}, std::pair{1.0f, 1.0f}})
    {
        src[idx(Source::ModWheel)] = wheel;
        out.fill(0.0f);
        m.evaluate(src, out);
        REQUIRE_THAT(out[idx(Target::FilterCutoff)], WithinAbs(expected, 1e-6));
    }

    // Bipolare Amount-Mod-Quelle (LFO) wird auf 0..1 abgebildet.
    ModSlot l = makeSlot(Source::Velocity, Target::FilterCutoff, 1.0f);
    l.amountMod = Source::Lfo2;
    m.setSlot(0, l);
    src[idx(Source::Lfo2)] = 0.0f; // -> 0.5
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::FilterCutoff)], WithinAbs(0.5f, 1e-6));
    src[idx(Source::Lfo2)] = -1.0f; // -> 0
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::FilterCutoff)], WithinAbs(0.0f, 1e-6));
}

TEST_CASE("bipolar flag maps unipolar source to -1..1")
{
    ModMatrix m;
    ModSlot s = makeSlot(Source::Velocity, Target::FilterCutoff, 1.0f);
    s.bipolarSource = true;
    m.setSlot(0, s);
    ModSlot b = makeSlot(Source::Lfo1, Target::FilterResonance, 1.0f);
    b.bipolarSource = true; // bereits bipolar: unveraendert
    m.setSlot(1, b);
    auto src = zeroSources();
    TargetValues out;
    src[idx(Source::Lfo1)] = -0.5f;

    for (auto [v, expected] : {std::pair{0.0f, -1.0f}, std::pair{0.5f, 0.0f}, std::pair{1.0f, 1.0f}})
    {
        src[idx(Source::Velocity)] = v;
        out.fill(0.0f);
        m.evaluate(src, out);
        REQUIRE_THAT(out[idx(Target::FilterCutoff)], WithinAbs(expected, 1e-6));
        REQUIRE_THAT(out[idx(Target::FilterResonance)], WithinAbs(-0.5f, 1e-6));
    }
}

TEST_CASE("modulator targets are reachable")
{
    ModMatrix m;
    m.setSlot(0, makeSlot(Source::Drift1, Target::Lfo1Rate, 1.0f));
    auto src = zeroSources();
    src[idx(Source::Drift1)] = 0.3f;
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::Lfo1Rate)], WithinAbs(0.3f, 1e-6));
}

TEST_CASE("no slot touches memory outside arrays when target is Count")
{
    ModMatrix m;
    m.setSlot(0, makeSlot(Source::Velocity, Target::Count, 1.0f));
    m.setSlot(1, makeSlot(Source::Count, Target::FilterCutoff, 1.0f));
    ModSlot bad = makeSlot(Source::Velocity, Target::FilterCutoff, 1.0f);
    bad.amountMod = Source::Count;
    m.setSlot(2, bad);
    auto src = zeroSources();
    src[idx(Source::Velocity)] = 1.0f;
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE(out[idx(Target::FilterCutoff)] == 1.0f); // nur Slot 2 wirkt (Faktor 1)
    for (int i = 0; i < idx(Target::Count); ++i)
        if (i != idx(Target::FilterCutoff))
            REQUIRE(out[i] == 0.0f);
}

TEST_CASE("non-finite source values are sanitized")
{
    ModMatrix m;
    m.setSlot(0, makeSlot(Source::Velocity, Target::FilterCutoff, 1.0f));
    auto src = zeroSources();
    src[idx(Source::Velocity)] = std::numeric_limits<float>::quiet_NaN();
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE(out[idx(Target::FilterCutoff)] == 0.0f);
}

TEST_CASE("all 32 slots are evaluated")
{
    ModMatrix m;
    static_assert(kNumSlots == 32 && kSlotsPerGroup == 8);
    for (int i = 0; i < kNumSlots; ++i)
        m.setSlot(i, makeSlot(Source::Velocity, Target::FilterCutoff, 1.0f));
    auto src = zeroSources();
    src[idx(Source::Velocity)] = 1.0f;
    TargetValues out;
    out.fill(0.0f);
    m.evaluate(src, out);
    REQUIRE_THAT(out[idx(Target::FilterCutoff)], WithinAbs(32.0f, 1e-4));
}

TEST_CASE("targetRange is positive and finite for every target")
{
    for (int i = 0; i < idx(Target::Count); ++i)
    {
        const float r = targetRange(static_cast<Target>(i));
        REQUIRE(std::isfinite(r));
        REQUIRE(r > 0.0f);
    }
    REQUIRE(targetRange(Target::FilterCutoff) == 5.0f);
    REQUIRE(targetRange(Target::TextureResonatorFrequency) == 4.0f);
    REQUIRE(targetRange(Target::DelayTime) == 2.0f);
    REQUIRE(targetRange(Target::Lfo3Rate) == 4.0f);
    REQUIRE(targetRange(Target::Drift2Rate) == 4.0f);
    REQUIRE(targetRange(Target::Osc3Pitch) == 24.0f);
    REQUIRE(targetRange(Target::ShimmerPitchShift) == 12.0f);
    REQUIRE(targetRange(Target::Osc2FineTune) == 100.0f);
    REQUIRE(targetRange(Target::TextureBitDepth) == 15.0f);
    REQUIRE(targetRange(Target::TextureCrushRate) == 63.0f);
    REQUIRE(targetRange(Target::OutputVolume) == 24.0f);
    REQUIRE(targetRange(Target::FilterResonance) == 1.0f);
}

TEST_CASE("target names are unique and groups are valid")
{
    std::set<std::string> names;
    for (int i = 0; i < idx(Target::Count); ++i)
    {
        const auto t = static_cast<Target>(i);
        const char* n = targetName(t);
        REQUIRE(n != nullptr);
        REQUIRE(std::strlen(n) > 0);
        REQUIRE(names.insert(n).second);
        const int g = targetGroup(t);
        REQUIRE(g >= 0);
        REQUIRE(g < kNumTargetGroups);
        REQUIRE(targetGroupName(g) != nullptr);
    }
    REQUIRE(std::string(targetName(Target::FilterCutoff)) == "Filter Cutoff");
    REQUIRE(std::string(targetName(Target::Osc1Pitch)) == "Osc 1 Pitch");
    REQUIRE(std::string(targetName(Target::Lfo2Rate)) == "LFO 2 Rate");
}
