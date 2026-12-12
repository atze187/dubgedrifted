#include "plugin/ui/PerformanceView.h"
#include <algorithm>
#include <cmath>
#include "plugin/ui/FxList.h"
#include "plugin/ui/PanelLook.h"
#include "plugin/ui/SourceScope.h"

namespace dd::ui {

namespace {
constexpr int kGraphGap = 12;       // minimum gap between the graphs (at scale 1)
constexpr int kStripMaxH = 190;     // the modulation strip grows with the free height up to this (scale 1)
constexpr int kCtrlH = 116;         // compact control row at scale 1 (title + two rows)
constexpr int kTitleH = 16;
constexpr int kSectionGap = 8;
constexpr int kReadH = 30;          // scope readouts at scale 1, same as VectorScope::readoutHeight()
constexpr int kScopeReadFrames = 4096;
constexpr int kEmptyTicksToClear = 5;

struct SliderSpec
{
    const char* id;
    const char* caption;
};
const SliderSpec kSliders[5] = {{"dd.output.volume", "Volume dB"}, {"dd.delay.feedback", "Delay Feedback"},
                                {"dd.reverb.mix", "Reverb Mix"}, {"dd.shimmer.mix", "Shimmer Mix"},
                                {"dd.filter.cutoff", "Filter Cutoff"}};
const FxBlock kBlocks[4] = {FxBlock::Filter, FxBlock::Texture, FxBlock::Delay, FxBlock::Space};

// Source index (0..10, the order of the 11 meter outputs) of a source, -1 for any other.
int meterIndex(Source s)
{
    const int v = static_cast<int>(s);
    return v >= static_cast<int>(Source::Lfo1) && v <= static_cast<int>(Source::Envelope) ? v - static_cast<int>(Source::Lfo1) : -1;
}
} // namespace

PerformanceView::PerformanceView(DubgedriftedProcessor& processor) : processor_(processor), strip_(processor.parameters())
{
    readL_.assign(static_cast<std::size_t>(processor.scopeBuffer().capacity()), 0.0f);
    readR_.assign(readL_.size(), 0.0f);

    addAndMakeVisible(spectrum_);
    addAndMakeVisible(spectrogram_);
    addAndMakeVisible(scope_);
    addAndMakeVisible(strip_);

    auto& apvts = processor.parameters();
    for (std::size_t i = 0; i < sliders_.size(); ++i)
    {
        sliders_[i] = std::make_unique<ParamSlider>(apvts, kSliders[i].id, kSliders[i].caption);
        addAndMakeVisible(*sliders_[i]);
    }
    freeze_ = std::make_unique<ParamToggle>(apvts, "dd.reverb.freeze", "Freeze");
    addAndMakeVisible(*freeze_);
    for (std::size_t o = 0; o < 4; ++o)
    {
        modes_[o] = std::make_unique<ParamCombo>(apvts, "dd.osc" + juce::String(static_cast<int>(o) + 1) + ".mode");
        addAndMakeVisible(*modes_[o]);
        styleCaption(modeLabels_[o], "Osc " + juce::String(static_cast<int>(o) + 1));
        addAndMakeVisible(modeLabels_[o]);
    }
    for (std::size_t b = 0; b < 4; ++b)
    {
        auto btn = std::make_unique<juce::TextButton>(juce::String("BYPASS ") + fxBlockName(kBlocks[b]));
        btn->setClickingTogglesState(true);
        auto* raw = btn.get();
        btn->onClick = [this, raw, b] { processor_.setFxBypass(kBlocks[b], raw->getToggleState()); };
        addAndMakeVisible(*btn);
        bypass_[b] = std::move(btn);
    }
    syncFromState();
}

PerformanceView::~PerformanceView() { stopTimer(); }

bool PerformanceView::isActive() const
{
    return viewActive_ && (showingOverride_.has_value() ? *showingOverride_ : isShowing());
}

void PerformanceView::setViewActive(bool active)
{
    viewActive_ = active;
    updateRunState();
}

void PerformanceView::updateRunState()
{
    if (isActive())
    {
        if (!juce::Timer::isTimerRunning())
        {
            lastTickMs_ = juce::Time::getMillisecondCounterHiRes();
            syncFromState();
            startTimerHz(30);
        }
    }
    else
        stopTimer();
}

void PerformanceView::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = std::clamp((now - lastTickMs_) / 1000.0, 0.005, 0.25);
    lastTickMs_ = now;
    tick(dt);
}

void PerformanceView::syncFromState()
{
    const auto state = processor_.getPluginState();
    for (std::size_t b = 0; b < 4; ++b)
        bypass_[b]->setToggleState(state.bypass[static_cast<std::size_t>(kBlocks[b])], juce::dontSendNotification);
}

void PerformanceView::tick(double dt)
{
    if (!isActive())
        return;

    // 1. audio -> UI: everything that arrived since the last tick
    const int n = processor_.scopeBuffer().read(readL_.data(), readR_.data(), static_cast<int>(readL_.size()));
    // No frames (host stopped or bypassed): after a few empty ticks the history is cleared so the display decays
    // to silence instead of freezing on the last block.
    emptyTicks_ = n > 0 ? 0 : emptyTicks_ + 1;
    if (emptyTicks_ >= kEmptyTicksToClear)
        histCount_ = 0;
    if (n > 0)
    {
        const int keep = std::min(n, SpectrumView::kFftSize);
        const int old = std::min(histCount_, SpectrumView::kFftSize - keep);
        std::move(histL_.end() - old, histL_.end(), histL_.begin() + (SpectrumView::kFftSize - keep - old));
        std::move(histR_.end() - old, histR_.end(), histR_.begin() + (SpectrumView::kFftSize - keep - old));
        std::copy(readL_.begin() + (n - keep), readL_.begin() + n, histL_.end() - keep);
        std::copy(readR_.begin() + (n - keep), readR_.begin() + n, histR_.end() - keep);
        histCount_ = std::min(SpectrumView::kFftSize, old + keep);
    }

    // 2. analysis
    const double sr = processor_.getSampleRate();
    spectrum_.setSampleRate(sr > 0.0 ? sr : 48000.0);
    spectrum_.analyse(histL_.data() + (SpectrumView::kFftSize - histCount_), histR_.data() + (SpectrumView::kFftSize - histCount_), histCount_);
    spectrogram_.update(dt, spectrum_.bands());
    const int sn = std::min(n, kScopeReadFrames);
    scope_.update(readL_.data() + (n - sn), readR_.data() + (n - sn), sn, dt);

    // 3. modulation: strip tiles, stripes on the sliders, bypass buttons
    const auto meter = processor_.meterSnapshot();
    const auto state = processor_.getPluginState();
    std::array<bool, ModStrip::kNumTiles> active{};
    for (std::size_t i = 0; i < state.slots.size(); ++i)
    {
        if (!isLiveSlot(state, i))
            continue;
        const ModSlot& m = state.slots[i];
        for (const Source s : {m.source, m.amountMod})
            if (const int k = meterIndex(s); k >= 0)
                active[static_cast<std::size_t>(k)] = true;
    }
    strip_.feed(meter, active, dt);
    feedModulationStripes(*this, state, meter);
    for (std::size_t b = 0; b < 4; ++b)
        bypass_[b]->setToggleState(state.bypass[static_cast<std::size_t>(kBlocks[b])], juce::dontSendNotification);
}

ParamSlider* PerformanceView::sliderFor(const juce::String& id)
{
    for (auto& s : sliders_)
        if (s->paramId() == id)
            return s.get();
    return nullptr;
}

void PerformanceView::paint(juce::Graphics& g)
{
    static const char* const titles[3] = {"PERFORMANCE", "OSCILLATOR MODE", "EFFECT BYPASS"};
    for (std::size_t i = 0; i < groupBounds_.size(); ++i)
    {
        const auto b = groupBounds_[i];
        g.setColour(panel::kStrip);
        g.fillRect(b);
        g.setColour(panel::kEdge);
        g.drawRect(b, 1);
        g.setColour(panel::kText);
        g.setFont(panel::mono(10.0f, true));
        g.drawText(titles[i], b.withHeight(kTitleH).reduced(6, 0), juce::Justification::centredLeft);
    }
}

void PerformanceView::resized()
{
    const auto area = getLocalBounds();
    const int graphsW = 90 * kCellPitch * 2 + 36 * kCellPitch + 2 * kGraphGap;
    const int graphsH = 36 * kCellPitch + kReadH;
    const float byWidth = static_cast<float>(area.getWidth()) / static_cast<float>(graphsW);
    const float byHeight = 0.5f * static_cast<float>(area.getHeight()) / static_cast<float>(graphsH);
    cellScale_ = std::clamp(std::min(byWidth, byHeight), 0.5f, 1.6f);
    spectrum_.setCellScale(cellScale_);
    spectrogram_.setCellScale(cellScale_);
    scope_.setCellScale(cellScale_);

    const int w1 = spectrum_.grid().width(), w2 = spectrogram_.grid().width(), w3 = scope_.grid().width();
    const int rowH = scope_.grid().height() + scope_.readoutHeight();
    const int gap = std::max(kGraphGap / 2, (area.getWidth() - w1 - w2 - w3) / 2);
    spectrum_.setBounds(0, 0, w1, spectrum_.grid().height());
    spectrogram_.setBounds(w1 + gap, 0, w2, spectrogram_.grid().height());
    scope_.setBounds(w1 + w2 + 2 * gap, 0, w3, rowH);

    // Below the graphs: the modulation strip right under them, the control row at the bottom. The strip
    // takes the height the compact control row leaves, up to a maximum; anything beyond that stays as
    // air between the two.
    const float f = std::clamp(cellScale_, 0.8f, 1.6f);
    const int sGap = juce::roundToInt(kSectionGap * f);
    const int below = std::max(0, area.getHeight() - rowH - sGap);
    const int ctrlH = std::min(below / 2, juce::roundToInt(kCtrlH * f));
    const int stripH = std::clamp(below - ctrlH - sGap, 0, juce::roundToInt(kStripMaxH * f));
    strip_.setBounds(0, rowH + sGap, area.getWidth(), std::max(stripH, 0));
    auto rest = area.withTrimmedTop(area.getHeight() - ctrlH);

    // three groups: sliders (3 x 2 grid), oscillator modes (2 x 2), bypass (2 x 2)
    const int wMix = rest.getWidth() / 2, wOsc = rest.getWidth() * 28 / 100;
    groupBounds_[0] = rest.removeFromLeft(wMix);
    rest.removeFromLeft(sGap);
    groupBounds_[1] = rest.removeFromLeft(wOsc - sGap);
    rest.removeFromLeft(sGap);
    groupBounds_[2] = rest;

    const auto inner = [](juce::Rectangle<int> g) { return g.reduced(6, 4).withTrimmedTop(kTitleH - 2); };
    auto mix = inner(groupBounds_[0]);
    std::vector<juce::Component*> items;
    for (auto& sl : sliders_)
        items.push_back(sl.get());
    items.push_back(freeze_.get());
    const int mixRowH = (mix.getHeight() - 6) / 2;
    layoutGrid(mix, items, 3, mixRowH, 6);
    freeze_->setBounds(freeze_->getBounds().withTrimmedTop(std::max(0, mixRowH - 24)));

    auto osc = inner(groupBounds_[1]);
    const int oscRowH = (osc.getHeight() - 6) / 2;
    const int oscColW = (osc.getWidth() - 8) / 2;
    for (std::size_t o = 0; o < 4; ++o)
    {
        const int col = static_cast<int>(o) % 2, row = static_cast<int>(o) / 2;
        auto cell = juce::Rectangle<int>(osc.getX() + col * (oscColW + 8), osc.getY() + row * (oscRowH + 6), oscColW, oscRowH);
        modeLabels_[o].setBounds(cell.removeFromLeft(std::min(38, cell.getWidth() / 3)));
        modes_[o]->setBounds(cell.withSizeKeepingCentre(cell.getWidth(), std::min(cell.getHeight(), 26)));
    }

    auto byp = inner(groupBounds_[2]);
    const int bypRowH = (byp.getHeight() - 6) / 2;
    const int bypColW = (byp.getWidth() - 6) / 2;
    for (std::size_t b = 0; b < 4; ++b)
    {
        const int col = static_cast<int>(b) % 2, row = static_cast<int>(b) / 2;
        bypass_[b]->setBounds(byp.getX() + col * (bypColW + 6), byp.getY() + row * (bypRowH + 6), bypColW,
                              std::min(bypRowH, 28));
    }
}

} // namespace dd::ui
