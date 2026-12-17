#include "plugin/ui/ModPanel.h"
#include <cmath>
#include "plugin/ui/SourceScope.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

namespace {
constexpr int kTabH = 18;
constexpr int kRowH = 30;

const char* const kTabNames[ModPanel::kNumTabs] = {"LFO 1", "LFO 2", "LFO 3", "LFO 4", "DRIFT", "RANDOM", "ENV", "CC"};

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

ModPanel::ModPanel(DubgedriftedProcessor& processor) : apvts_(processor.parameters()), cc_(processor)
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
    addChildComponent(cc_);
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
    cc_.setVisible(t == Tab::Cc);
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
    else if (t == Tab::Env)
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
    for (int i = 0; i < 11; ++i)
        feedSourceScope(scopes_[static_cast<std::size_t>(i)], i, m, apvts_, dt);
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
    // Rows shrink with the panel (never below what a captioned slider needs); the panel is only
    // guaranteed kMinPageH of height for a page.
    const int gap = area.getHeight() >= 106 ? 8 : 4;
    if (ti <= 3)
    {
        scopes_[static_cast<std::size_t>(ti)].setBounds(area.removeFromLeft(std::max(120, area.getWidth() * 3 / 10)));
        area.removeFromLeft(10);
        // shape, rate, sync, division / hostLock, retrigger, depth, phase / three drifts
        const int rowH = std::clamp((area.getHeight() - 2 * gap) / 3, ParamSlider::kMinHeight, kRowH);
        const int trim = std::clamp(rowH - 20, 0, 10); // combos and toggles are 20 high at most
        auto row1 = area.removeFromTop(rowH);
        area.removeFromTop(gap);
        auto row2 = area.removeFromTop(rowH);
        area.removeFromTop(gap);
        auto row3 = area.removeFromTop(rowH);
        const int w1 = row1.getWidth();
        ctl(0)->setBounds(row1.removeFromLeft(w1 * 2 / 10).withTrimmedTop(trim));
        row1.removeFromLeft(gap);
        ctl(1)->setBounds(row1.removeFromLeft(w1 * 4 / 10));
        row1.removeFromLeft(gap);
        ctl(2)->setBounds(row1.removeFromLeft(w1 / 12).withTrimmedTop(trim));
        row1.removeFromLeft(gap);
        ctl(3)->setBounds(row1.withTrimmedTop(trim));
        const int w2 = row2.getWidth();
        ctl(4)->setBounds(row2.removeFromLeft(w2 / 6).withTrimmedTop(trim));
        row2.removeFromLeft(gap);
        ctl(5)->setBounds(row2.removeFromLeft(w2 / 6).withTrimmedTop(trim));
        row2.removeFromLeft(gap);
        layoutGrid(row2, {ctl(6), ctl(7)}, 2, rowH, gap);
        layoutGrid(row3, {ctl(8), ctl(9), ctl(10)}, 3, rowH, gap);
    }
    else if (t == Tab::Drift)
    {
        const int rowH = std::min(kRowH + 6, area.getHeight() / 4);
        const int ctlH = std::min(kRowH, rowH);
        for (int i = 0; i < 4; ++i)
        {
            auto r = area.removeFromTop(rowH);
            rowLabels_[static_cast<std::size_t>(i)].setBounds(r.removeFromLeft(70).withHeight(std::min(16, rowH)));
            driftScope(i).setBounds(r.removeFromLeft(std::max(100, r.getWidth() / 4)).reduced(0, 2));
            r.removeFromLeft(10);
            const auto base = static_cast<std::size_t>(i) * 3;
            layoutGrid(r.withHeight(ctlH), {ctl(base), ctl(base + 1), ctl(base + 2)}, 3, ctlH, 8);
        }
    }
    else if (t == Tab::Random)
    {
        const int rowH = std::min(kRowH * 2 + 6, area.getHeight() / 2);
        const int lineGap = rowH >= 2 * kRowH + 4 ? 4 : 0;
        const int lineH = std::min(kRowH, (rowH - lineGap) / 2);
        const int trim = std::clamp(lineH - 20, 0, 10);
        for (int i = 0; i < 2; ++i)
        {
            auto r = area.removeFromTop(rowH);
            rowLabels_[static_cast<std::size_t>(i)].setBounds(r.removeFromLeft(70).withHeight(16));
            randomScope(i).setBounds(r.removeFromLeft(std::max(100, r.getWidth() / 4)).reduced(0, 2));
            r.removeFromLeft(10);
            const auto b = static_cast<std::size_t>(i) * 6;
            auto top = r.removeFromTop(lineH);
            r.removeFromTop(lineGap);
            ctl(b)->setBounds(top.removeFromLeft(top.getWidth() / 5).withTrimmedTop(trim));
            top.removeFromLeft(8);
            ctl(b + 1)->setBounds(top.removeFromLeft(top.getWidth() * 2 / 3));
            top.removeFromLeft(8);
            ctl(b + 2)->setBounds(top.withTrimmedTop(trim));
            auto bottom = r.removeFromTop(lineH);
            ctl(b + 3)->setBounds(bottom.removeFromLeft(bottom.getWidth() / 5).withTrimmedTop(trim));
            bottom.removeFromLeft(8);
            ctl(b + 4)->setBounds(bottom.removeFromLeft(bottom.getWidth() * 2 / 3));
            bottom.removeFromLeft(8);
            ctl(b + 5)->setBounds(bottom.withTrimmedTop(trim));
        }
    }
    else if (t == Tab::Cc)
        cc_.setBounds(area);
    else
    {
        scopes_[10].setBounds(area.removeFromLeft(std::max(120, area.getWidth() * 3 / 10)));
        area.removeFromLeft(10);
        const int rowH = std::clamp((area.getHeight() - 2 * gap) / 3, ParamSlider::kMinHeight, kRowH);
        layoutGrid(area, {ctl(0), ctl(1), ctl(2), ctl(3), ctl(4)}, 2, rowH, gap);
    }
}

void ModPanel::resized()
{
    auto area = getLocalBounds().reduced(6, 4);
    auto tabs = area.removeFromTop(kTabH);
    const int w = tabs.getWidth() / kNumTabs;
    for (auto& b : tabButtons_)
        b->setBounds(tabs.removeFromLeft(w).reduced(1, 0));
    area.removeFromTop(4);
    layoutPage(tab_, area);
}

} // namespace dd::ui
