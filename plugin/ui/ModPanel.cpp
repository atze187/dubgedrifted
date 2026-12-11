#include "plugin/ui/ModPanel.h"
#include <cmath>
#include "engine/Sync.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
constexpr int kTabH = 20;
constexpr int kRowH = 30;
constexpr float kPi = 3.14159265f;

const char* const kTabNames[ModPanel::kNumTabs] = {"LFO 1", "LFO 2", "LFO 3", "LFO 4", "DRIFT", "RANDOM", "ENV"};

// One period of the LFO shapes (index of dd.lfoN.shape) for the position dot.
float lfoCurve(int shape, float ph)
{
    switch (shape)
    {
        case 0: return std::sin(2.0f * kPi * ph);
        case 1: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
        case 2: return 2.0f * ph - 1.0f;
        case 3: return 1.0f - 2.0f * ph;
        case 4: return ph < 0.5f ? 1.0f : -1.0f;
        default: return std::sin(2.0f * kPi * ph);
    }
}
} // namespace

template <class T, class... Args>
T* ModPanel::add(Page& p, Args&&... args)
{
    auto c = std::make_unique<T>(std::forward<Args>(args)...);
    T* raw = c.get();
    addChildComponent(*c);
    p.controls.push_back(std::move(c));
    return raw;
}

ModPanel::ModPanel(juce::AudioProcessorValueTreeState& apvts) : apvts_(apvts)
{
    for (std::size_t t = 0; t < kNumTabs; ++t)
    {
        auto b = std::make_unique<juce::TextButton>(kTabNames[t]);
        b->setClickingTogglesState(false);
        b->onClick = [this, t] { setTab(static_cast<Tab>(t)); };
        addAndMakeVisible(*b);
        tabButtons_[t] = std::move(b);
    }
    for (int i = 0; i < 4; ++i)
        buildLfo(i);
    buildDrift();
    buildRandom();
    buildEnv();
    for (auto& s : scopes_)
        addChildComponent(s);
    for (auto& l : rowLabels_)
    {
        styleCaption(l, "");
        l.setFont(panel::mono(10.0f, true));
        l.setColour(juce::Label::textColourId, panel::kText);
        addChildComponent(l);
    }
    setTab(Tab::Lfo1);
}

float ModPanel::value(const juce::String& id) const
{
    const auto* v = apvts_.getRawParameterValue(id);
    return v != nullptr ? v->load() : 0.0f;
}

void ModPanel::buildLfo(int i)
{
    auto& p = pages_[static_cast<std::size_t>(i)];
    const juce::String id = "dd.lfo" + juce::String(i + 1) + ".";
    add<ParamCombo>(p, apvts_, id + "shape");
    add<ParamSlider>(p, apvts_, id + "rate", "Rate Hz");
    add<ParamToggle>(p, apvts_, id + "sync", "Sync");
    add<ParamCombo>(p, apvts_, id + "division");
    add<ParamToggle>(p, apvts_, id + "hostLock", "Host Lock");
    add<ParamToggle>(p, apvts_, id + "retrigger", "Retrigger");
    add<ParamSlider>(p, apvts_, id + "depth", "Depth");
    add<ParamSlider>(p, apvts_, id + "phase", "Phase");
    add<ParamSlider>(p, apvts_, id + "rateDrift", "Rate Drift");
    add<ParamSlider>(p, apvts_, id + "depthDrift", "Depth Drift");
    add<ParamSlider>(p, apvts_, id + "shapeDrift", "Shape Drift");
}

void ModPanel::buildDrift()
{
    auto& p = pages_[static_cast<std::size_t>(Tab::Drift)];
    for (int i = 0; i < 4; ++i)
    {
        const juce::String id = "dd.drift" + juce::String(i + 1) + ".";
        add<ParamSlider>(p, apvts_, id + "rate", "Rate Hz");
        add<ParamSlider>(p, apvts_, id + "range", "Range");
        add<ParamSlider>(p, apvts_, id + "smoothing", "Smoothing");
    }
}

void ModPanel::buildRandom()
{
    auto& p = pages_[static_cast<std::size_t>(Tab::Random)];
    for (int i = 0; i < 2; ++i)
    {
        const juce::String id = "dd.random" + juce::String(i + 1) + ".";
        add<ParamCombo>(p, apvts_, id + "mode");
        add<ParamSlider>(p, apvts_, id + "rate", "Rate Hz");
        add<ParamToggle>(p, apvts_, id + "sync", "Sync");
        add<ParamCombo>(p, apvts_, id + "division");
        add<ParamSlider>(p, apvts_, id + "slewTime", "Slew s");
        add<ParamToggle>(p, apvts_, id + "noteTrigger", "Note Trig");
    }
}

void ModPanel::buildEnv()
{
    auto& p = pages_[static_cast<std::size_t>(Tab::Env)];
    add<ParamSlider>(p, apvts_, "dd.env.attack", "Attack");
    add<ParamSlider>(p, apvts_, "dd.env.hold", "Hold");
    add<ParamSlider>(p, apvts_, "dd.env.decay", "Decay");
    add<ParamSlider>(p, apvts_, "dd.env.sustain", "Sustain");
    add<ParamSlider>(p, apvts_, "dd.env.release", "Release");
}

void ModPanel::setTab(Tab t)
{
    tab_ = t;
    for (std::size_t i = 0; i < kNumTabs; ++i)
    {
        tabButtons_[i]->setToggleState(i == static_cast<std::size_t>(t), juce::dontSendNotification);
        for (auto& c : pages_[i].controls)
            c->setVisible(i == static_cast<std::size_t>(t));
    }
    for (auto& s : scopes_)
        s.setVisible(false);
    for (auto& l : rowLabels_)
        l.setVisible(false);
    const auto ti = static_cast<int>(t);
    if (ti <= 3)
        scopes_[static_cast<std::size_t>(ti)].setVisible(true);
    else if (t == Tab::Drift)
        for (std::size_t i = 4; i < 8; ++i)
            scopes_[i].setVisible(true);
    else if (t == Tab::Random)
        for (std::size_t i = 8; i < 10; ++i)
            scopes_[i].setVisible(true);
    else
        scopes_[10].setVisible(true);
    const int rows = t == Tab::Drift ? 4 : t == Tab::Random ? 2 : 0;
    for (int r = 0; r < rows; ++r)
    {
        auto& l = rowLabels_[static_cast<std::size_t>(r)];
        l.setText((t == Tab::Drift ? "DRIFT " : "RANDOM ") + juce::String(r + 1), juce::dontSendNotification);
        l.setVisible(true);
    }
    resized();
    repaint();
}

void ModPanel::feed(const Engine::Meter& m, double dt)
{
    for (int i = 0; i < 4; ++i)
    {
        auto& s = lfoScope(i);
        const juce::String id = "dd.lfo" + juce::String(i + 1) + ".";
        s.push(m.lfo[i]);
        double period = 0.0;
        if (value(id + "sync") >= 0.5f)
            period = syncSeconds(SyncDivision{juce::roundToInt(value(id + "division"))}, kAssumedBpm);
        else if (value(id + "rate") > 0.0f)
            period = 1.0 / static_cast<double>(value(id + "rate"));
        s.setPeriodSeconds(period);
        const int shape = juce::roundToInt(value(id + "shape"));
        if (shape <= 4)
            s.setCurve([shape](float ph) { return lfoCurve(shape, ph); });
        else
            s.setCurve({}); // Random, S&H: keine feste Kurve, der Punkt sitzt auf dem letzten Wert
        s.advance(dt);
        driftScope(i).push(m.drift[i]);
        const auto dr = value("dd.drift" + juce::String(i + 1) + ".rate");
        driftScope(i).setPeriodSeconds(dr > 0.0f ? 1.0 / static_cast<double>(dr) : 0.0);
        driftScope(i).advance(dt);
    }
    for (int i = 0; i < 2; ++i)
    {
        const juce::String id = "dd.random" + juce::String(i + 1) + ".";
        randomScope(i).push(m.random[i]);
        double period = 0.0;
        if (value(id + "sync") >= 0.5f)
            period = syncSeconds(SyncDivision{juce::roundToInt(value(id + "division"))}, kAssumedBpm);
        else if (value(id + "rate") > 0.0f)
            period = 1.0 / static_cast<double>(value(id + "rate"));
        randomScope(i).setPeriodSeconds(period);
        randomScope(i).advance(dt);
    }
    envScope().push(m.envelope);
}

void ModPanel::paint(juce::Graphics& g)
{
    g.setColour(panel::kStrip);
    g.fillRect(getLocalBounds());
    g.setColour(panel::kEdge);
    g.drawRect(getLocalBounds(), 1);
}

void ModPanel::layoutPage(Tab t, juce::Rectangle<int> area)
{
    auto& p = pages_[static_cast<std::size_t>(t)];
    auto ctl = [&p](std::size_t i) { return p.controls[i].get(); };
    const auto ti = static_cast<int>(t);
    if (ti <= 3)
    {
        scopes_[static_cast<std::size_t>(ti)].setBounds(area.removeFromLeft(std::max(120, area.getWidth() * 3 / 10)));
        area.removeFromLeft(10);
        // shape, rate, sync, division / hostLock, retrigger, depth, phase / three drifts
        const int gap = 8;
        auto row1 = area.removeFromTop(kRowH);
        area.removeFromTop(gap);
        auto row2 = area.removeFromTop(kRowH);
        area.removeFromTop(gap);
        auto row3 = area.removeFromTop(kRowH);
        const int w1 = row1.getWidth();
        ctl(0)->setBounds(row1.removeFromLeft(w1 * 2 / 10).withTrimmedTop(10));
        row1.removeFromLeft(gap);
        ctl(1)->setBounds(row1.removeFromLeft(w1 * 4 / 10));
        row1.removeFromLeft(gap);
        ctl(2)->setBounds(row1.removeFromLeft(w1 / 12).withTrimmedTop(10));
        row1.removeFromLeft(gap);
        ctl(3)->setBounds(row1.withTrimmedTop(10));
        const int w2 = row2.getWidth();
        ctl(4)->setBounds(row2.removeFromLeft(w2 / 6).withTrimmedTop(10));
        row2.removeFromLeft(gap);
        ctl(5)->setBounds(row2.removeFromLeft(w2 / 6).withTrimmedTop(10));
        row2.removeFromLeft(gap);
        layoutGrid(row2, {ctl(6), ctl(7)}, 2, kRowH, gap);
        layoutGrid(row3, {ctl(8), ctl(9), ctl(10)}, 3, kRowH, gap);
    }
    else if (t == Tab::Drift)
    {
        const int rowH = std::min(kRowH + 6, area.getHeight() / 4);
        for (int i = 0; i < 4; ++i)
        {
            auto r = area.removeFromTop(rowH);
            rowLabels_[static_cast<std::size_t>(i)].setBounds(r.removeFromLeft(70));
            driftScope(i).setBounds(r.removeFromLeft(std::max(100, r.getWidth() / 4)).reduced(0, 2));
            r.removeFromLeft(10);
            const auto base = static_cast<std::size_t>(i) * 3;
            layoutGrid(r.withHeight(kRowH), {ctl(base), ctl(base + 1), ctl(base + 2)}, 3, kRowH, 8);
        }
    }
    else if (t == Tab::Random)
    {
        const int rowH = std::min(kRowH * 2 + 6, area.getHeight() / 2);
        for (int i = 0; i < 2; ++i)
        {
            auto r = area.removeFromTop(rowH);
            rowLabels_[static_cast<std::size_t>(i)].setBounds(r.removeFromLeft(70).withHeight(16));
            randomScope(i).setBounds(r.removeFromLeft(std::max(100, r.getWidth() / 4)).reduced(0, 2));
            r.removeFromLeft(10);
            const auto b = static_cast<std::size_t>(i) * 6;
            auto top = r.removeFromTop(kRowH);
            r.removeFromTop(4);
            ctl(b)->setBounds(top.removeFromLeft(top.getWidth() / 5).withTrimmedTop(10));
            top.removeFromLeft(8);
            ctl(b + 1)->setBounds(top.removeFromLeft(top.getWidth() * 2 / 3));
            top.removeFromLeft(8);
            ctl(b + 2)->setBounds(top.withTrimmedTop(10));
            auto bottom = r.removeFromTop(kRowH);
            ctl(b + 3)->setBounds(bottom.removeFromLeft(bottom.getWidth() / 5).withTrimmedTop(10));
            bottom.removeFromLeft(8);
            ctl(b + 4)->setBounds(bottom.removeFromLeft(bottom.getWidth() * 2 / 3));
            bottom.removeFromLeft(8);
            ctl(b + 5)->setBounds(bottom.withTrimmedTop(10));
        }
    }
    else
    {
        scopes_[10].setBounds(area.removeFromLeft(std::max(120, area.getWidth() * 3 / 10)));
        area.removeFromLeft(10);
        layoutGrid(area, {ctl(0), ctl(1), ctl(2), ctl(3), ctl(4)}, 2, kRowH, 8);
    }
}

void ModPanel::resized()
{
    auto area = getLocalBounds().reduced(6);
    auto tabs = area.removeFromTop(kTabH);
    const int w = tabs.getWidth() / kNumTabs;
    for (auto& b : tabButtons_)
        b->setBounds(tabs.removeFromLeft(w).reduced(1, 0));
    area.removeFromTop(8);
    layoutPage(tab_, area);
}

} // namespace dd::ui
