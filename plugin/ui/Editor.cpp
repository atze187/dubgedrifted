#include "plugin/ui/Editor.h"
#include <algorithm>
#include <cmath>
#include "plugin/UiTrace.h"

namespace dd::ui {

namespace {
constexpr int kHeaderH = 34;   // at the start size
constexpr int kMargin = 8;
constexpr int kGap = 6;
constexpr int kViewButtonW = 84;
constexpr int kCpuW = 84;
constexpr int kButtonH = 22;

// Window size relative to the start size, so the header grows and shrinks with the window.
float scaleFor(int w, int h)
{
    const float s = std::min(static_cast<float>(w) / kEditorWidth, static_cast<float>(h) / kEditorHeight);
    return std::clamp(s, 0.75f, 1.5f);
}
} // namespace

Editor::Editor(DubgedriftedProcessor& processor) : juce::AudioProcessorEditor(processor) {
    trace::log("editor created");
    setLookAndFeel(&look_);

    addAndMakeVisible(presetBarSlot_);
    presetBar_ = std::make_unique<PresetBar>(processor);
    presetBarSlot_.addAndMakeVisible(*presetBar_);

    for (auto v : {View::Edit, View::Performance}) {
        auto& b = viewButton(v);
        b.setClickingTogglesState(false);
        b.onClick = [this, v] { setView(v); };
        addAndMakeVisible(b);
    }

    cpuMeter_.setSource([&processor] { return processor.cpuLoadPercent(); });
    addAndMakeVisible(cpuMeter_);

    addAndMakeVisible(editContent_);
    editView_ = std::make_unique<EditView>(processor);
    editContent_.addAndMakeVisible(*editView_);
    addChildComponent(performanceContent_);
    performanceView_ = std::make_unique<PerformanceView>(processor);
    performanceContent_.addAndMakeVisible(*performanceView_);

    setResizable(true, true);
    setResizeLimits(kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
    setSize(kEditorWidth, kEditorHeight);
    setView(View::Edit);
}

Editor::~Editor() {
    trace::log("editor destroyed");
    performanceView_.reset(); // stops its timer
    editView_.reset();
    presetBar_.reset();       // stops its timer, closes an open dialog
    cpuMeter_.setSource({});  // stops the timer and drops the processor reference
    setLookAndFeel(nullptr);
}

void Editor::setView(View v) {
    view_ = v;
    editContent_.setVisible(v == View::Edit);
    performanceContent_.setVisible(v == View::Performance);
    editButton_.setToggleState(v == View::Edit, juce::dontSendNotification);
    performanceButton_.setToggleState(v == View::Performance, juce::dontSendNotification);
    performanceView_->setViewActive(v == View::Performance);
}

void Editor::visibilityChanged() { performanceView_->updateRunState(); }

void Editor::parentHierarchyChanged() { performanceView_->updateRunState(); }

void Editor::paint(juce::Graphics& g) {
    g.fillAll(panel::kWindow);
    const int headerH = juce::roundToInt(kHeaderH * scaleFor(getWidth(), getHeight()));
    g.setColour(panel::kStrip);
    g.fillRect(0, 0, getWidth(), headerH);
    g.setColour(panel::kEdge);
    g.drawHorizontalLine(headerH - 1, 0.0f, static_cast<float>(getWidth()));
}

void Editor::resized() {
    const float s = scaleFor(getWidth(), getHeight());
    const int headerH = juce::roundToInt(kHeaderH * s);
    const int margin = juce::roundToInt(kMargin * s);
    const int gap = juce::roundToInt(kGap * s);
    const int buttonH = std::min(headerH - 2, juce::roundToInt(kButtonH * s));
    const int viewW = juce::roundToInt(kViewButtonW * s);
    const int cpuW = juce::roundToInt(kCpuW * s);

    auto header = juce::Rectangle<int>(0, 0, getWidth(), headerH).reduced(margin, 0);
    const int y = (headerH - buttonH) / 2;
    auto row = header.withHeight(buttonH).withY(y);
    cpuMeter_.setBounds(row.removeFromRight(cpuW));
    row.removeFromRight(gap);
    performanceButton_.setBounds(row.removeFromRight(viewW));
    editButton_.setBounds(row.removeFromRight(viewW));
    row.removeFromRight(gap);
    presetBarSlot_.setBounds(row);
    presetBar_->setBounds(presetBarSlot_.getLocalBounds());

    auto content = juce::Rectangle<int>(0, headerH, getWidth(), getHeight() - headerH);
    content.reduce(margin, margin);
    editContent_.setBounds(content);
    performanceContent_.setBounds(content);
    editView_->setBounds(editContent_.getLocalBounds());
    performanceView_->setBounds(performanceContent_.getLocalBounds());
}

}  // namespace dd::ui
