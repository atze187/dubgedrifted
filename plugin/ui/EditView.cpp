#include "plugin/ui/EditView.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

void MatrixPlaceholder::paint(juce::Graphics& g)
{
    g.setColour(panel::kStrip);
    g.fillRect(getLocalBounds());
    g.setColour(panel::kEdge);
    g.drawRect(getLocalBounds(), 1);
    g.setColour(panel::kDim);
    g.setFont(panel::mono(10.0f));
    g.drawText("MODULATION MATRIX", getLocalBounds(), juce::Justification::centred, false);
}

EditView::EditView(DubgedriftedProcessor& processor)
    : processor_(processor), osc_(processor.parameters()), modPanel_(processor.parameters()),
      fxPanel_(processor.parameters())
{
    addAndMakeVisible(osc_);
    addAndMakeVisible(modPanel_);
    addAndMakeVisible(fxList_);
    addAndMakeVisible(fxPanel_);
    addAndMakeVisible(matrix_);

    fxList_.onSelected = [this](FxBlock b) {
        selected_ = b;
        fxPanel_.showBlock(b);
    };
    fxList_.onOrderChanged = [this](const FxOrder& o) {
        auto s = processor_.getPluginState();
        s.order = o;
        processor_.setPluginState(s);
    };
    fxList_.onBypass = [this](FxBlock b, bool bypassed) {
        auto s = processor_.getPluginState();
        s.bypass[static_cast<std::size_t>(b)] = bypassed;
        processor_.setPluginState(s);
    };
    syncFromState();
    startTimerHz(30);
}

EditView::~EditView() { stopTimer(); }

void EditView::syncFromState()
{
    const auto s = processor_.getPluginState();
    fxList_.setContext(s.order, selected_, s.bypass);
}

void EditView::tick()
{
    modPanel_.feed(processor_.meterSnapshot(), 1.0 / 30.0);
    syncFromState();
}

void EditView::resized()
{
    constexpr int gap = 8;
    auto area = getLocalBounds();
    auto right = area.removeFromRight(juce::jlimit(300, 420, area.getWidth() * 3 / 10));
    area.removeFromRight(gap);

    const int listH = std::min(4 * 28, right.getHeight() / 3);
    fxList_.setBounds(right.removeFromTop(listH));
    right.removeFromTop(gap);
    fxPanel_.setBounds(right);

    const int matrixH = juce::jlimit(60, 260, area.getHeight() / 4);
    matrix_.setBounds(area.removeFromBottom(matrixH));
    area.removeFromBottom(gap);
    const int modH = juce::jlimit(150, 210, area.getHeight() * 2 / 5);
    modPanel_.setBounds(area.removeFromBottom(modH));
    area.removeFromBottom(gap);
    osc_.setBounds(area);
}

} // namespace dd::ui
