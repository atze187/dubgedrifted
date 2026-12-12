// The opt-in UI trace (DD_TRACE_UI=1): off by default, and nothing is written while it is off.
#include <catch2/catch_test_macros.hpp>
#include <juce_events/juce_events.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/UiTrace.h"

using namespace dd;

TEST_CASE("UI trace is off without the environment variable and writes nothing", "[trace]")
{
    if (juce::SystemStats::getEnvironmentVariable("DD_TRACE_UI", {}).startsWith("1"))
        SKIP("DD_TRACE_UI=1 is set in this environment");
    CHECK_FALSE(trace::enabled());

    juce::ScopedJuceInitialiser_GUI gui;
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dd-trace-test-off.log");
    file.deleteFile();
    trace::setLogPathForTest(file);
    {
        DubgedriftedProcessor proc;
        proc.prepareToPlay(48000.0, 256);
        trace::log("must not appear");
    }
    CHECK_FALSE(file.exists());
    trace::setLogPathForTest({});
}

TEST_CASE("UI trace writes timestamped lines with a thread tag when enabled", "[trace]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dd-trace-test-on.log");
    file.deleteFile();
    trace::setLogPathForTest(file);
    trace::setEnabledForTest(true);
    {
        DubgedriftedProcessor proc;
        proc.prepareToPlay(48000.0, 256);
        trace::log("hello");
    }
    trace::setEnabledForTest(false);
    trace::setLogPathForTest({});
    const auto text = file.loadFileAsString();
    CHECK(text.contains("header: dubgedrifted"));
    CHECK(text.contains("pid "));
    CHECK(text.contains("prepareToPlay sr=48000"));
    CHECK(text.contains("[msg] hello"));
    file.deleteFile();
}
