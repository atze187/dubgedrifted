#include <catch2/catch_test_macros.hpp>
#include "engine/VoiceAllocator.h"

using dd::OscMode;

TEST_CASE("allocator takes first free midi-capable oscillator")
{
    dd::VoiceAllocator a;
    a.setModes({OscMode::Auto, OscMode::Auto, OscMode::Both, OscMode::Midi});
    REQUIRE(a.noteOn(60).osc == 2);
    REQUIRE(a.noteOn(64).osc == 3);
}

TEST_CASE("allocator steals the oldest note when full")
{
    dd::VoiceAllocator a;
    a.setModes({OscMode::Auto, OscMode::Auto, OscMode::Both, OscMode::Midi});
    a.noteOn(60);
    a.noteOn(64);
    const auto r = a.noteOn(67);
    REQUIRE(r.stolenNote == 60);
    REQUIRE(r.osc == 2);
    REQUIRE(a.noteOff(60) == -1);
    REQUIRE(a.noteFor(2) == 67);
    REQUIRE(a.lastNote() == 67);
}

TEST_CASE("all auto means no note is ever allocated")
{
    dd::VoiceAllocator a;
    a.setModes({OscMode::Auto, OscMode::Auto, OscMode::Auto, OscMode::Auto});
    REQUIRE(a.noteOn(60).osc == -1);
    REQUIRE_FALSE(a.anyHeld());
}

TEST_CASE("same note twice does not occupy two oscillators")
{
    dd::VoiceAllocator a;
    a.setModes({OscMode::Midi, OscMode::Midi, OscMode::Midi, OscMode::Midi});
    const auto first = a.noteOn(60);
    const auto second = a.noteOn(60);
    REQUIRE(first.osc == second.osc);
    REQUIRE(second.stolenNote == -1);
    REQUIRE(a.noteOff(60) == first.osc);
    REQUIRE_FALSE(a.anyHeld());
}

TEST_CASE("allNotesOff clears everything")
{
    dd::VoiceAllocator a;
    a.setModes({OscMode::Midi, OscMode::Both, OscMode::Auto, OscMode::Midi});
    a.noteOn(60);
    a.noteOn(62);
    REQUIRE(a.anyHeld());
    a.allNotesOff();
    REQUIRE_FALSE(a.anyHeld());
    REQUIRE(a.noteFor(0) == -1);
}
