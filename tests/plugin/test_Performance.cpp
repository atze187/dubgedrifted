// Performance view: ScopeBuffer, spectrum, vector scope, spectrogram, cell grid, performance controls.
#include <atomic>
#include <cmath>
#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <thread>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ScopeBuffer.h"
#include "plugin/ui/CellGrid.h"
#include "plugin/ui/Editor.h"
#include "plugin/ui/ModStrip.h"
#include "plugin/ui/PanelLook.h"
#include "plugin/ui/PerformanceView.h"
#include "plugin/ui/Spectrogram.h"
#include "plugin/ui/SpectrumView.h"
#include "plugin/ui/VectorScope.h"

using namespace dd;

namespace {
std::vector<float> sine(double hz, double sr, int n, float amp, int start = 0)
{
    std::vector<float> v(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        v[static_cast<std::size_t>(i)] =
            amp * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * hz * (i + start) / sr));
    return v;
}

// Paints a component into an image (software renderer, no window needed).
juce::Image render(juce::Component& c)
{
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
    juce::Graphics g(img);
    c.paintEntireComponent(g, false);
    return img;
}

// Widths of the runs of pixels that differ from the background along row y, and the distances of their starts.
struct Runs
{
    std::vector<int> widths, pitches;
};
Runs scanRow(const juce::Image& img, int y, juce::Colour background)
{
    Runs r;
    int runStart = -1, lastStart = -1;
    for (int x = 0; x <= img.getWidth(); ++x)
    {
        const bool on = x < img.getWidth() && img.getPixelAt(x, y) != background;
        if (on && runStart < 0)
            runStart = x;
        if (!on && runStart >= 0)
        {
            r.widths.push_back(x - runStart);
            if (lastStart >= 0)
                r.pitches.push_back(runStart - lastStart);
            lastStart = runStart;
            runStart = -1;
        }
    }
    return r;
}

Runs scanColumn(const juce::Image& img, int x, juce::Colour background, int height)
{
    juce::Image rot(juce::Image::ARGB, height, 1, true);
    for (int yy = 0; yy < height; ++yy)
        rot.setPixelAt(yy, 0, img.getPixelAt(x, yy));
    return scanRow(rot, 0, background);
}

juce::Colour panel_background() { return ui::panel::kLcd; }
} // namespace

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

TEST_CASE("spectrum of a 1 kHz sine peaks at 1 kHz", "[performance][spectrum]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    constexpr double sr = 48000.0;
    constexpr int n = ui::SpectrumView::kFftSize;
    const double binHz = sr / n;
    const int expectedBin = static_cast<int>(std::lround(1000.0 / binHz));

    auto check = [&](ui::SpectrumView& sv) {
        const auto& bins = sv.binAmplitudes();
        const int peak = static_cast<int>(std::max_element(bins.begin(), bins.end()) - bins.begin());
        CHECK(std::abs(peak - expectedBin) <= 1);
        CHECK(bins[static_cast<std::size_t>(peak)] == Catch::Approx(0.5f).margin(0.06)); // amplitude 0.5
        const auto& b = sv.instantBands();
        const int band = static_cast<int>(std::max_element(b.begin(), b.end()) - b.begin());
        CHECK(std::abs(band - ui::SpectrumView::bandForHz(1000.0)) <= 1);
    };

    // 1. straight into the analysis
    const auto x = sine(1000.0, sr, n, 0.5f);
    ui::SpectrumView sv;
    sv.setSampleRate(sr);
    sv.analyse(x.data(), x.data(), n);
    check(sv);

    // 2. through the real path: processor scope buffer -> performance view tick
    DubgedriftedProcessor proc;
    proc.setRateAndBufferSizeDetails(sr, 256);
    proc.prepareToPlay(sr, 256);
    ui::PerformanceView view(proc);
    view.setSize(1100, 600);
    view.setShowingOverrideForTest(true);
    view.setViewActive(true);
    proc.scopeBuffer().push(x.data(), x.data(), n);
    view.tick();
    check(view.spectrum());
}

TEST_CASE("vector scope draws silence and nan without crashing", "[performance][scope]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::VectorScope vs;
    vs.setSize(vs.grid().width(), vs.grid().height() + 40);
    std::vector<float> zero(512, 0.0f), bad(512);
    for (std::size_t i = 0; i < bad.size(); ++i)
        bad[i] = i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN()
                            : (i % 3 == 1 ? std::numeric_limits<float>::infinity() : 1.0e30f);
    vs.update(zero.data(), zero.data(), 512, 1.0 / 30.0);
    render(vs);
    for (int cy = 0; cy < ui::VectorScope::kCells; ++cy)
        for (int cx = 0; cx < ui::VectorScope::kCells; ++cx)
            REQUIRE(vs.cellEnergy(cx, cy) == 0.0f);
    vs.update(bad.data(), zero.data(), 512, 1.0 / 30.0);
    vs.update(zero.data(), bad.data(), 512, 1.0 / 30.0);
    vs.update(bad.data(), bad.data(), 512, 1.0 / 30.0);
    vs.update(nullptr, nullptr, 0, 1.0 / 30.0);
    vs.update(zero.data(), zero.data(), 512, std::numeric_limits<double>::quiet_NaN());
    render(vs);
    for (int cy = 0; cy < ui::VectorScope::kCells; ++cy)
        for (int cx = 0; cx < ui::VectorScope::kCells; ++cx)
        {
            const float e = vs.cellEnergy(cx, cy);
            REQUIRE(std::isfinite(e));
            REQUIRE(e >= 0.0f);
            REQUIRE(e <= 1.0f);
        }
    CHECK(std::isfinite(vs.correlation()));
}

TEST_CASE("all three graphs use the same cell pitch and size", "[performance][grid]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    static_assert(ui::kCellPitch == 5 && ui::kCellSize == 4);
    ui::SpectrumView spectrum;
    ui::Spectrogram spectrogram;
    ui::VectorScope scope;
    juce::Component* comps[3] = {&spectrum, &spectrogram, &scope};
    const ui::CellGrid* grids[3] = {&spectrum.grid(), &spectrogram.grid(), &scope.grid()};

    // geometry the graphs report, at several window scales (identical for all three)
    for (const float scale : {1.0f, 2.0f, 0.8f})
    {
        spectrum.setCellScale(scale);
        spectrogram.setCellScale(scale);
        scope.setCellScale(scale);
        for (const auto* g : grids)
        {
            const auto a = g->cellRect(0, 0), b = g->cellRect(1, 1), c = g->cellRect(2, 2);
            CHECK(a.getWidth() == grids[0]->cellRect(0, 0).getWidth());
            CHECK(a.getHeight() == a.getWidth());
            CHECK(b.getX() - a.getX() == grids[0]->cellRect(1, 1).getX() - grids[0]->cellRect(0, 0).getX());
            CHECK(c.getY() - b.getY() == b.getX() - a.getX());
            CHECK(a.getWidth() == juce::roundToInt(ui::kCellSize * scale));
            CHECK(b.getX() - a.getX() == juce::roundToInt(ui::kCellPitch * scale));
        }
    }

    // and what really is painted at scale 1: run widths = kCellSize, run starts = kCellPitch apart
    spectrum.setCellScale(1.0f);
    spectrogram.setCellScale(1.0f);
    scope.setCellScale(1.0f);
    for (int i = 0; i < 3; ++i)
        comps[i]->setSize(grids[i]->width(), grids[i]->height() + 40);
    for (int i = 0; i < 3; ++i)
    {
        INFO("graph " << i);
        const auto img = render(*comps[i]);
        const auto cell = grids[i]->cellRect(0, 0);
        // a row through the middle of the first cell row, and one through the gap above the second row
        const auto runs = scanRow(img, cell.getCentreY(), panel_background());
        REQUIRE(runs.widths.size() >= 30);
        for (const int w : runs.widths)
            CHECK(w == ui::kCellSize);
        for (const int p : runs.pitches)
            CHECK(p == ui::kCellPitch);
        const int cellRows = i == 0 ? 24 : grids[i]->rows; // the spectrum ends in text rows
        const auto col = scanColumn(img, cell.getCentreX(), panel_background(), grids[i]->cellRect(0, cellRows - 1).getBottom());
        for (const int w : col.widths)
            CHECK(w == ui::kCellSize);
        for (const int p : col.pitches)
            CHECK(p == ui::kCellPitch);
    }
}

TEST_CASE("spectrum has 90 bands and 24 segments, bands are log spaced", "[performance][spectrum]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    static_assert(ui::SpectrumView::kBands == 90 && ui::SpectrumView::kSegments == 24);
    ui::SpectrumView sv;
    CHECK(sv.grid().cols == 90);
    CHECK(sv.grid().rows == 24 + 3); // plus three label rows
    CHECK(ui::SpectrumView::bandLowHz(0) == Catch::Approx(30.0).epsilon(1e-6));
    CHECK(ui::SpectrumView::bandLowHz(90) == Catch::Approx(18000.0).epsilon(1e-6));
    const double ratio = ui::SpectrumView::bandLowHz(1) / ui::SpectrumView::bandLowHz(0);
    for (int i = 1; i < 90; ++i)
        CHECK(ui::SpectrumView::bandLowHz(i + 1) / ui::SpectrumView::bandLowHz(i) == Catch::Approx(ratio).epsilon(1e-9));
    for (const double hz : {31.0, 100.0, 1000.0, 10000.0, 17900.0})
    {
        const int b = ui::SpectrumView::bandForHz(hz);
        CHECK(ui::SpectrumView::bandLowHz(b) <= hz);
        CHECK(ui::SpectrumView::bandLowHz(b + 1) > hz);
    }

    // silence lights no segment; a full-scale sine lights all 24 segments of its band and never more
    sv.setSampleRate(48000.0);
    std::vector<float> noise(4096);
    sv.analyse(noise.data(), noise.data(), 4096);
    for (int b = 0; b < 90; ++b)
        CHECK(sv.litSegments(b) == 0);
    noise = sine(48000.0 / 4096.0 * 85.0, 48000.0, 4096, 1.0f); // on a bin centre
    sv.analyse(noise.data(), noise.data(), 4096);
    int most = 0;
    for (int b = 0; b < 90; ++b)
    {
        CHECK(sv.litSegments(b) <= 24);
        most = std::max(most, sv.litSegments(b));
    }
    CHECK(most == 24);
    CHECK(sv.litSegments(ui::SpectrumView::bandForHz(996.0)) == 24);
}

TEST_CASE("spectrogram shifts by one column per update and keeps 90 x 30 cells", "[performance][spectrogram]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::Spectrogram sg;
    CHECK(sg.grid().cols == 90);
    CHECK(sg.grid().rows == 30);
    std::array<float, 90> a{}, b{};
    for (int i = 0; i < 90; ++i)
    {
        a[static_cast<std::size_t>(i)] = i < 45 ? 1.0f : 0.0f;
        b[static_cast<std::size_t>(i)] = i >= 45 ? 1.0f : 0.0f;
    }
    sg.addColumn(a);
    CHECK(sg.columnsAdded() == 1);
    // top row = highest 3 bands, bottom row = lowest
    CHECK(sg.cellStep(89, 29) > 0);
    CHECK(sg.cellStep(89, 0) == 0);
    sg.addColumn(b);
    CHECK(sg.columnsAdded() == 2);
    for (int row = 0; row < 30; ++row)
    {
        CHECK(sg.cellStep(89, row) == (row < 15 ? 6 : 0)); // b: the upper half
        CHECK(sg.cellStep(88, row) == (row >= 15 ? 6 : 0)); // a moved one column left
        CHECK(sg.cellStep(87, row) == 0);
    }
    // the colour steps: 6 steps, monotone with the level
    std::array<float, 90> ramp{};
    for (int i = 0; i < 90; ++i)
        ramp[static_cast<std::size_t>(i)] = static_cast<float>(i) / 89.0f;
    sg.addColumn(ramp);
    int prev = -1, maxStep = 0;
    for (int row = 29; row >= 0; --row)
    {
        CHECK(sg.cellStep(89, row) >= prev);
        prev = sg.cellStep(89, row);
        maxStep = std::max(maxStep, prev);
    }
    CHECK(maxStep == ui::Spectrogram::kSteps);
    // timing: one column per 60 s / 90, whatever the UI rate: 30 Hz ticks for 2 s give 3 columns
    ui::Spectrogram timed;
    int added = 0;
    for (int tick = 0; tick < 60; ++tick)
        added += timed.update(1.0 / 30.0, a) ? 1 : 0;
    CHECK(added == 3);
    CHECK(timed.columnsAdded() == 3);
}

TEST_CASE("vector scope cells fade after the samples stop", "[performance][scope]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::VectorScope vs;
    const auto x = sine(440.0, 48000.0, 1600, 0.8f);
    const auto y = sine(440.0, 48000.0, 1600, 0.4f, 7);
    vs.update(x.data(), y.data(), 1600, 1.0 / 30.0);
    auto total = [&] {
        float t = 0.0f;
        for (int cy = 0; cy < 36; ++cy)
            for (int cx = 0; cx < 36; ++cx)
                t += vs.cellEnergy(cx, cy);
        return t;
    };
    const float lit = total();
    CHECK(lit > 1.0f);
    // a mono signal sits on the vertical axis (M), centre column
    vs.update(nullptr, nullptr, 0, 1.0 / 30.0);
    const float afterOne = total();
    CHECK(afterOne < lit);
    CHECK(afterOne > 0.0f);
    float prev = afterOne;
    for (int i = 0; i < 90; ++i) // 3 s of silence
    {
        vs.update(nullptr, nullptr, 0, 1.0 / 30.0);
        const float t = total();
        CHECK(t <= prev);
        prev = t;
    }
    CHECK(prev < 0.02f * lit);

    // mono = vertical line (x = 0), hard-left = diagonal
    ui::VectorScope mono;
    const auto m = sine(440.0, 48000.0, 1600, 0.8f);
    mono.update(m.data(), m.data(), 1600, 1.0 / 30.0);
    float off = 0.0f, on = 0.0f;
    for (int cy = 0; cy < 36; ++cy)
        for (int cx = 0; cx < 36; ++cx)
            (cx == 18 ? on : off) += mono.cellEnergy(cx, cy);
    CHECK(on > 0.0f);
    CHECK(off == 0.0f);
    CHECK(mono.correlation() > 0.99f);
}

TEST_CASE("hidden window or edit view does no analysis work", "[performance][timer]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    std::unique_ptr<juce::AudioProcessorEditor> base(proc.createEditor());
    auto& ed = *dynamic_cast<ui::Editor*>(base.get());
    auto& pv = ed.performanceView();
    const auto x = sine(1000.0, 48000.0, 4096, 0.5f);
    proc.scopeBuffer().push(x.data(), x.data(), 4096);

    // Edit view active: nothing runs, even when the window is up
    ed.addToDesktop(0);
    ed.setVisible(true);
    const bool realWindow = ed.isShowing();
    if (!realWindow)
    {
        WARN("no window system: the test pretends the window shows");
        pv.setShowingOverrideForTest(true);
    }
    ed.setView(ui::Editor::View::Edit);
    const int before = ui::SpectrumView::analysisCount();
    CHECK_FALSE(pv.isTimerRunning());
    pv.tick();
    pv.tick();
    CHECK(ui::SpectrumView::analysisCount() == before);

    // Performance view and the window shows: the timer runs and analysis happens
    ed.setView(ui::Editor::View::Performance);
    CHECK(pv.isTimerRunning());
    pv.tick();
    CHECK(ui::SpectrumView::analysisCount() == before + 1);
    pv.tick();
    CHECK(ui::SpectrumView::analysisCount() == before + 2);

    // back to the Edit view: stops again
    ed.setView(ui::Editor::View::Edit);
    CHECK_FALSE(pv.isTimerRunning());
    pv.tick();
    CHECK(ui::SpectrumView::analysisCount() == before + 2);

    // Performance view but the window is gone (hidden): no timer, no analysis
    ed.setView(ui::Editor::View::Performance);
    REQUIRE(pv.isTimerRunning());
    if (realWindow)
        ed.setVisible(false);
    else
        pv.setShowingOverrideForTest(false);
    pv.updateRunState();
    CHECK_FALSE(pv.isTimerRunning());
    const int hidden = ui::SpectrumView::analysisCount();
    pv.tick();
    CHECK(ui::SpectrumView::analysisCount() == hidden);

    // the scope buffer is not drained while hidden (no analysis work at all)
    proc.scopeBuffer().push(x.data(), x.data(), 4096);
    pv.tick();
    CHECK(proc.scopeBuffer().available() > 0);
    ed.removeFromDesktop();
}

TEST_CASE("performance controls share parameters with the edit view", "[performance][controls]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> base(proc.createEditor());
    auto& ed = *dynamic_cast<ui::Editor*>(base.get());
    auto& pv = ed.performanceView();
    auto& edit = ed.editView();

    auto editSlider = [&](const juce::String& id) -> ui::ParamSlider* {
        ui::ParamSlider* found = nullptr;
        ui::forEachParamSlider(edit, [&](ui::ParamSlider& s) {
            if (s.paramId() == id)
                found = &s;
        });
        return found;
    };

    // slider in the performance view -> same parameter -> slider in the edit view
    for (const char* id : {"dd.output.volume", "dd.delay.feedback", "dd.reverb.mix", "dd.shimmer.mix", "dd.filter.cutoff"})
    {
        INFO(id);
        auto* perf = pv.sliderFor(id);
        auto* other = editSlider(id);
        REQUIRE(perf != nullptr);
        REQUIRE(other != nullptr);
        auto* p = proc.parameters().getParameter(id);
        const float target = p->convertFrom0to1(0.37f);
        perf->slider().setValue(target, juce::sendNotificationSync);
        CHECK(proc.parameters().getRawParameterValue(id)->load() == Catch::Approx(target).epsilon(1e-3));
        CHECK(other->slider().getValue() == Catch::Approx(perf->slider().getValue()).epsilon(1e-3));
        // and the other way round
        const float back = p->convertFrom0to1(0.81f);
        other->slider().setValue(back, juce::sendNotificationSync);
        CHECK(perf->slider().getValue() == Catch::Approx(other->slider().getValue()).epsilon(1e-3));
    }

    // freeze toggle and the oscillator modes are the same parameters
    pv.freezeToggle().setToggleState(true, juce::sendNotificationSync);
    CHECK(proc.parameters().getRawParameterValue("dd.reverb.freeze")->load() > 0.5f);
    for (int o = 0; o < 4; ++o)
    {
        pv.modeCombo(o).setSelectedItemIndex(2, juce::sendNotificationSync); // BOTH
        CHECK(juce::roundToInt(proc.parameters().getRawParameterValue("dd.osc" + juce::String(o + 1) + ".mode")->load()) == 2);
        CHECK(ed.editView().oscPanel().modeButton(o, 2).getToggleState());
    }
    proc.parameters().getParameter("dd.osc1.mode")->setValueNotifyingHost(0.0f);
    CHECK(pv.modeCombo(0).getSelectedItemIndex() == 0);

    // bypass: button -> processor state -> edit view's list, and back
    pv.bypassButton(FxBlock::Delay).setToggleState(true, juce::sendNotificationSync); // a click
    CHECK(proc.getPluginState().bypass[static_cast<std::size_t>(FxBlock::Delay)]);
    edit.syncFromState();
    CHECK(edit.fxList().isBypassed(FxBlock::Delay));
    proc.setFxBypass(FxBlock::Space, true); // as the edit view's list does
    pv.syncFromState();
    CHECK(pv.bypassButton(FxBlock::Space).getToggleState());
    pv.bypassButton(FxBlock::Delay).setToggleState(false, juce::sendNotificationSync);
    CHECK_FALSE(proc.getPluginState().bypass[static_cast<std::size_t>(FxBlock::Delay)]);
}

TEST_CASE("mod strip shows the sources that are routed in the matrix", "[performance][modstrip]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    ui::ModStrip strip;
    strip.setSize(900, 90);
    Engine::Meter m{};
    m.lfo[1] = 0.5f;
    m.envelope = 0.25f;
    std::array<bool, ui::ModStrip::kNumTiles> active{};
    strip.feed(m, active, 1.0 / 30.0);
    CHECK(strip.activeCount() == 0);
    active[1] = true;  // LFO 2
    active[10] = true; // envelope
    strip.feed(m, active, 1.0 / 30.0);
    CHECK(strip.activeCount() == 2);
    CHECK(strip.tileShown(1));
    CHECK_FALSE(strip.tileShown(0));
    CHECK(strip.valueText(1) == "+0.50");
    CHECK(strip.valueText(10) == "+0.25");
    CHECK(strip.scope(1).sampleCount() == 1);
    CHECK(strip.scope(0).sampleCount() == 0); // inactive tiles are not fed
    render(strip);
}

// Not part of the normal run: renders the Performance view with synthetic audio into DD_SNAPSHOT_DIR
// (run with "[.snapshot]").
TEST_CASE("performance view snapshot", "[.snapshot]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto dir = juce::SystemStats::getEnvironmentVariable("DD_SNAPSHOT_DIR", {});
    REQUIRE(dir.isNotEmpty());
    DubgedriftedProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    ModSlot slot;
    slot.on = true;
    slot.source = Source::Lfo1;
    slot.target = Target::FilterCutoff;
    slot.amount = 0.5f;
    auto st = proc.getPluginState();
    st.slots[0] = slot;
    slot.source = Source::Envelope;
    st.slots[1] = slot;
    proc.setPluginState(st);
    std::unique_ptr<juce::AudioProcessorEditor> base(proc.createEditor());
    auto& ed = *dynamic_cast<ui::Editor*>(base.get());
    for (const auto size : {juce::Point<int>(1200, 760), juce::Point<int>(900, 560)})
    {
        ed.setSize(size.x, size.y);
        ed.setView(ui::Editor::View::Performance);
        auto& pv = ed.performanceView();
        pv.setShowingOverrideForTest(true);
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 57, 0.9f), 0);
        for (int t = 0; t < 400; ++t)
        {
            for (int b = 0; b < 6; ++b)
            {
                buf.clear();
                proc.processBlock(buf, midi);
                midi.clear();
            }
            pv.tick(0.2); // fast clock so the spectrogram fills
        }
        const auto img = ed.createComponentSnapshot(ed.getLocalBounds());
        juce::File(dir).getChildFile("performance_" + juce::String(size.x) + ".png").deleteFile();
        juce::FileOutputStream out(juce::File(dir).getChildFile("performance_" + juce::String(size.x) + ".png"));
        juce::PNGImageFormat().writeImageToStream(img, out);
    }
}
