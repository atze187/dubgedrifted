#pragma once
#include <array>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/Engine.h"
#include "plugin/ui/CcPanel.h"
#include "plugin/ui/ModScope.h"
#include "plugin/ui/ParamControls.h"
#include "plugin/ui/SourceScope.h"

namespace dd::ui {

// Modulation source panel with the tabs LFO 1..4, DRIFT (four drift sources), RANDOM (two), ENV and CC.
// Each page up to ENV shows the parameters of its sources and a scope per source, with all controls bound
// to parameters; the CC page (CcPanel) edits the MIDI-learn assignments of the plugin state. the scopes are fed through feed() from the UI timer (engine meter snapshot).
//
// The LFO rate target of the matrix has no effect on tempo-synced LFOs; the page makes no claim
// either way. Periods are derived from the parameters; synced divisions use kAssumedBpm because the
// UI does not know the host tempo.
class ModPanel final : public juce::Component
{
public:
    enum class Tab { Lfo1, Lfo2, Lfo3, Lfo4, Drift, Random, Env, Cc };
    static constexpr int kNumTabs = 8;
    // Height at which every page (also four drift rows and two random rows) lays out without overlap.
    static constexpr int kMinHeight = 136;
    static constexpr double kAssumedBpm = ui::kAssumedBpm;

    explicit ModPanel(DubgedriftedProcessor& processor);

    CcPanel& ccPanel() { return cc_; }

    void setTab(Tab t);
    Tab tab() const { return tab_; }
    juce::TextButton& tabButton(Tab t) { return *tabButtons_[static_cast<std::size_t>(t)]; }

    // Pushes the meter values into the scopes and advances the position dots by dtSeconds.
    void feed(const Engine::Meter& meter, double dtSeconds);

    ModScope& lfoScope(int i) { return scopes_[static_cast<std::size_t>(std::clamp(i, 0, 3))]; }
    ModScope& driftScope(int i) { return scopes_[4 + static_cast<std::size_t>(std::clamp(i, 0, 3))]; }
    ModScope& randomScope(int i) { return scopes_[8 + static_cast<std::size_t>(std::clamp(i, 0, 1))]; }
    ModScope& envScope() { return scopes_[10]; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct Page
    {
        std::vector<std::unique_ptr<juce::Component>> controls;
        std::vector<juce::Label*> labels;
    };

    float value(const juce::String& id) const;
    void buildLfo(int i);
    void buildDrift();
    void buildRandom();
    void buildEnv();
    void layoutPage(Tab t, juce::Rectangle<int> area);
    template <class T, class... Args>
    T* add(Page& p, Args&&... args);

    juce::AudioProcessorValueTreeState& apvts_;
    CcPanel cc_;
    Tab tab_ = Tab::Lfo1;
    std::array<std::unique_ptr<juce::TextButton>, kNumTabs> tabButtons_;
    std::array<ModScope, 11> scopes_;
    std::array<Page, kNumTabs> pages_;
    std::array<juce::Label, 6> rowLabels_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModPanel)
};

} // namespace dd::ui
