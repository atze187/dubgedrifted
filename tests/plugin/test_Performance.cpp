// Performance view: ScopeBuffer, spectrum, vector scope, spectrogram, cell grid, performance controls.
#include <atomic>
#include <cmath>
#include <limits>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ScopeBuffer.h"

using namespace dd;

TEST_CASE("scope buffer returns what was pushed in order", "[scope]")
{
    ScopeBuffer b(64);
    float l[10], r[10];
    for (int i = 0; i < 10; ++i)
    {
        l[i] = static_cast<float>(i);
        r[i] = -static_cast<float>(i);
    }
    b.push(l, r, 6);
    b.push(l + 6, r + 6, 4);
    float ol[16] = {}, orr[16] = {};
    CHECK(b.read(ol, orr, 4) == 4); // reads in pieces, oldest first
    for (int i = 0; i < 4; ++i)
    {
        CHECK(ol[i] == static_cast<float>(i));
        CHECK(orr[i] == -static_cast<float>(i));
    }
    CHECK(b.read(ol, orr, 16) == 6);
    for (int i = 0; i < 6; ++i)
        CHECK(ol[i] == static_cast<float>(4 + i));
    CHECK(b.read(ol, orr, 16) == 0);
}

TEST_CASE("scope buffer overflow drops the oldest data and never blocks", "[scope]")
{
    ScopeBuffer b(64); // capacity 64
    REQUIRE(b.capacity() == 64);
    std::vector<float> l(200), r(200);
    for (int i = 0; i < 200; ++i)
    {
        l[static_cast<std::size_t>(i)] = static_cast<float>(i);
        r[static_cast<std::size_t>(i)] = static_cast<float>(i) + 0.5f;
    }
    // 200 frames in one push and then 50 more without a read in between: nothing may block.
    b.push(l.data(), r.data(), 200);
    b.push(l.data(), r.data(), 50);
    std::vector<float> ol(256), orr(256);
    const int n = b.read(ol.data(), orr.data(), 256);
    REQUIRE(n == 64);
    // newest 64 frames: the last 14 of the first push (186..199) then 0..49
    for (int i = 0; i < 14; ++i)
        CHECK(ol[static_cast<std::size_t>(i)] == static_cast<float>(186 + i));
    for (int i = 0; i < 50; ++i)
    {
        CHECK(ol[static_cast<std::size_t>(14 + i)] == static_cast<float>(i));
        CHECK(orr[static_cast<std::size_t>(14 + i)] == static_cast<float>(i) + 0.5f);
    }
    // mono push (null right) duplicates the left channel
    ScopeBuffer m(8);
    m.push(l.data(), nullptr, 3);
    CHECK(m.read(ol.data(), orr.data(), 8) == 3);
    CHECK(orr[2] == 2.0f);
}

TEST_CASE("scope buffer is safe for one producer and one consumer", "[scope]")
{
    constexpr int kBlocks = 1'000'000, kFrames = 4; // counters up to 4 Mio are exact in a float
    ScopeBuffer b(4096);
    std::atomic<bool> done{false};
    std::thread producer([&] {
        float l[kFrames], r[kFrames];
        int counter = 0;
        for (int blk = 0; blk < kBlocks; ++blk)
        {
            for (int i = 0; i < kFrames; ++i, ++counter)
            {
                l[i] = static_cast<float>(counter);
                r[i] = -static_cast<float>(counter);
            }
            b.push(l, r, kFrames);
        }
        done.store(true, std::memory_order_release);
    });

    std::vector<float> l(1024), r(1024);
    float last = -1.0f;
    long long received = 0, bad = 0;
    auto drain = [&]() -> int {
        const int n = b.read(l.data(), r.data(), 1024);
        for (int i = 0; i < n; ++i)
        {
            const auto k = static_cast<std::size_t>(i);
            if (r[k] != -l[k] || l[k] <= last) // torn frame or out of order / repeated
                ++bad;
            last = l[k];
        }
        received += n;
        return n;
    };
    while (!done.load(std::memory_order_acquire))
        drain();
    while (drain() > 0) {}
    producer.join();
    CHECK(bad == 0);
    CHECK(received > 0);
    CHECK(last == static_cast<float>(kBlocks * kFrames - 1)); // the newest frame is never dropped
}

TEST_CASE("processor feeds the scope buffer with its output", "[scope]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor p;
    p.setRateAndBufferSizeDetails(48000.0, 256);
    p.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    for (int i = 0; i < 20; ++i)
    {
        buf.clear();
        p.processBlock(buf, midi);
        midi.clear();
    }
    // the last block is what the scope buffer ends with
    std::vector<float> l(65536), r(65536);
    const int n = p.scopeBuffer().read(l.data(), r.data(), 65536);
    REQUIRE(n >= 256);
    bool same = true, nonZero = false;
    for (int i = 0; i < 256; ++i)
    {
        same = same && l[static_cast<std::size_t>(n - 256 + i)] == buf.getSample(0, i)
               && r[static_cast<std::size_t>(n - 256 + i)] == buf.getSample(1, i);
        nonZero = nonZero || buf.getSample(0, i) != 0.0f;
    }
    CHECK(same);
    CHECK(nonZero);
}
