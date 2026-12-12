#pragma once
#include <memory>
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/CpuMeter.h"
#include "plugin/ui/EditView.h"
#include "plugin/ui/PanelLook.h"
#include "plugin/ui/PerformanceView.h"
#include "plugin/ui/PresetBar.h"

namespace dd::ui {

constexpr int kEditorWidth = 1200;
constexpr int kEditorHeight = 760;
constexpr int kMinWidth = 900;
constexpr int kMinHeight = 560;
constexpr int kMaxWidth = 1800;
constexpr int kMaxHeight = 1400;

// Editor frame: a header row (preset bar, Edit/Performance switch, CPU meter) above two content
// containers of which only the active one is visible. The header scales with the window; the
// containers take the rest. The processor must outlive the editor.
class Editor : public juce::AudioProcessorEditor {
public:
    enum class View { Edit, Performance };

    explicit Editor(DubgedriftedProcessor& processor);
    ~Editor() override;

    void setView(View v);
    View view() const { return view_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;

    // Containers that later tasks fill, and the header parts.
    juce::Component& editContent() { return editContent_; }
    EditView& editView() { return *editView_; }
    juce::Component& performanceContent() { return performanceContent_; }
    PerformanceView& performanceView() { return *performanceView_; }
    juce::Component& presetBarSlot() { return presetBarSlot_; }
    PresetBar& presetBar() { return *presetBar_; }
    CpuMeter& cpuMeter() { return cpuMeter_; }
    juce::TooltipWindow& tooltipWindow() { return tooltips_; }
    juce::TextButton& viewButton(View v) { return v == View::Edit ? editButton_ : performanceButton_; }

private:
    PanelLook look_;
    View view_ = View::Edit;
    juce::Component presetBarSlot_; // holds the preset bar
    std::unique_ptr<PresetBar> presetBar_;
    juce::TextButton editButton_{"EDIT"};
    juce::TextButton performanceButton_{"PERFORM"};
    CpuMeter cpuMeter_;
    juce::Component editContent_;
    std::unique_ptr<EditView> editView_;
    juce::Component performanceContent_;
    std::unique_ptr<PerformanceView> performanceView_;
    // Without a TooltipWindow JUCE never shows a tooltip. It is a child of the editor and declared last, so it
    // goes first on destruction (it only watches the mouse; nothing else holds a pointer to it).
    juce::TooltipWindow tooltips_{this, 700};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Editor)
};

}  // namespace dd::ui
