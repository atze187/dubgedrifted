// HostTransport: Playhead -> HostTime, Fortschreibung innerhalb des Blocks.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include "plugin/HostTransport.h"
#include "tests/plugin/PluginTestUtil.h"

using namespace dd;
using Catch::Approx;

TEST_CASE("host position needs bpm, ppq and seconds", "[transport]")
{
    CHECK_FALSE(readHostPosition(nullptr).time.valid);

    ddtest::FakePlayHead ph;
    CHECK_FALSE(readHostPosition(&ph).time.valid); // keine Position

    juce::AudioPlayHead::PositionInfo info;
    info.setBpm(120.0);
    info.setPpqPosition(4.0);
    ph.position = info;
    CHECK_FALSE(readHostPosition(&ph).time.valid); // Sekunden fehlen

    info.setTimeInSeconds(2.0);
    info.setIsPlaying(true);
    ph.position = info;
    const auto ok = readHostPosition(&ph);
    CHECK(ok.time.valid);
    CHECK(ok.playing);
    CHECK(ok.time.bpm == 120.0);
    CHECK(ok.time.ppqPosition == 4.0);
    CHECK(ok.time.seconds == 2.0);

    info.setBpm(0.0);
    ph.position = info;
    CHECK_FALSE(readHostPosition(&ph).time.valid);
    info.setBpm(std::numeric_limits<double>::quiet_NaN());
    ph.position = info;
    CHECK_FALSE(readHostPosition(&ph).time.valid);
    info.setBpm(120.0);
    info.setPpqPosition(std::numeric_limits<double>::infinity());
    ph.position = info;
    CHECK_FALSE(readHostPosition(&ph).time.valid);
}

TEST_CASE("host time advances inside the block only while playing", "[transport]")
{
    ddtest::FakePlayHead ph;
    ph.playingAt(48000, 48000.0, 120.0);
    auto pos = readHostPosition(&ph);
    const auto t0 = hostTimeAt(pos, 0, 48000.0);
    const auto t = hostTimeAt(pos, 480, 48000.0);
    CHECK(t.valid);
    CHECK(t0.seconds == Approx(1.0));
    CHECK(t.seconds == Approx(1.01));
    CHECK(t.ppqPosition == Approx(2.0 + 0.01 * 2.0));
    CHECK(t.bpm == 120.0);

    pos.playing = false;
    const auto s = hostTimeAt(pos, 480, 48000.0);
    CHECK(s.seconds == t0.seconds);
    CHECK(s.ppqPosition == t0.ppqPosition);

    HostPosition invalid;
    CHECK_FALSE(hostTimeAt(invalid, 100, 48000.0).valid);
}
