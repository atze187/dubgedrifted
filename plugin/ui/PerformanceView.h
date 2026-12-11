#pragma once
#include <array>
#include <memory>
#include <optional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/ModStrip.h"
#include "plugin/ui/ParamControls.h"
#include "plugin/ui/Spectrogram.h"
#include "plugin/ui/SpectrumView.h"
#include "plugin/ui/VectorScope.h"

namespace dd::ui {

// The Performance view: spectrum, spectrogram and vector scope (one row, all on the same LED cell grid
// and the same cell scale), the modulation strip, and the fixed performance controls (output volume,
// delay feedback, reverb mix, shimmer mix, filter cutoff, reverb freeze, the mode of each oscillator,
// bypass of the four effect blocks). The controls are bound to the same parameters / processor setters as
// the Edit view, so a change in one view shows in the other.
//
// Work happens only while the view is active (the editor shows the Performance view) and the window shows:
// then a 30 Hz timer drains the processor's ScopeBuffer, runs the spectrum analysis, advances the
// spectrogram and scope, feeds the modulation strip and the stripes of the sliders. Otherwise the timer is
// stopped and tick() does nothing. The processor must outlive the view.
class PerformanceView final : public juce::Component, private juce::Timer
{
public:
    explicit PerformanceView(DubgedriftedProcessor& processor);
    ~PerformanceView() override;

    // The editor tells the view whether the Performance view is the visible one.
    void setViewActive(bool active);
    // Starts or stops the timer by (active and window showing). Also called on visibility changes.
    void updateRunState();
    bool isActive() const;
    bool isTimerRunning() const { return juce::Timer::isTimerRunning(); }
    // Tests without a window system: replaces the isShowing() check; nullopt = use the real one.
    void setShowingOverrideForTest(std::optional<bool> showing) { showingOverride_ = showing; updateRunState(); }

    // One step of the timer (no-op while not active). dt: seconds since the last step.
    void tick(double dt = 1.0 / 30.0);
    // Reads the effect bypass flags from the processor state into the buttons.
    void syncFromState();

    SpectrumView& spectrum() { return spectrum_; }
    Spectrogram& spectrogram() { return spectrogram_; }
    VectorScope& vectorScope() { return scope_; }
    ModStrip& modStrip() { return strip_; }

    ParamSlider* sliderFor(const juce::String& paramId);
    ParamToggle& freezeToggle() { return *freeze_; }
    ParamCombo& modeCombo(int osc) { return *modes_[static_cast<std::size_t>(std::clamp(osc, 0, 3))]; }
    juce::TextButton& bypassButton(FxBlock b) { return *bypass_[static_cast<std::size_t>(b)]; }

    // Scale of the cell grids (all three the same), from the view size.
    float cellScale() const { return cellScale_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override { updateRunState(); }
    void parentHierarchyChanged() override { updateRunState(); }

private:
    void timerCallback() override;

    DubgedriftedProcessor& processor_;
    SpectrumView spectrum_;
    Spectrogram spectrogram_;
    VectorScope scope_;
    ModStrip strip_;

    std::array<std::unique_ptr<ParamSlider>, 5> sliders_;
    std::unique_ptr<ParamToggle> freeze_;
    std::array<std::unique_ptr<ParamCombo>, 4> modes_;
    std::array<juce::Label, 4> modeLabels_;
    std::array<std::unique_ptr<juce::TextButton>, 4> bypass_;

    bool viewActive_ = false;
    std::optional<bool> showingOverride_;
    float cellScale_ = 1.0f;
    double lastTickMs_ = 0.0;
    std::vector<float> readL_, readR_;
    std::array<float, SpectrumView::kFftSize> histL_{}, histR_{};
    int histCount_ = 0;
    int emptyTicks_ = 0;
    std::array<juce::Rectangle<int>, 3> groupBounds_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PerformanceView)
};

} // namespace dd::ui
