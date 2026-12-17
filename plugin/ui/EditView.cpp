#include "plugin/ui/EditView.h"
#include <array>
#include "plugin/ui/ParamControls.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

EditView::EditView(DubgedriftedProcessor& processor)
    : processor_(processor), osc_(processor.parameters()), modPanel_(processor),
      fxPanel_(processor.parameters()), matrix_(processor)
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
        processor_.setFxOrder(o);
    };
    fxList_.onBypass = [this](FxBlock b, bool bypassed) {
        processor_.setFxBypass(b, bypassed);
    };
    // the panel is never empty: the first block (Filter) is selected at the start
    selected_ = FxBlock::Filter;
    fxPanel_.showBlock(selected_);
    syncFromState();
    startTimerHz(30);
}

EditView::~EditView() { stopTimer(); }

void EditView::syncFromState() { syncFromState(processor_.getPluginState()); }

void EditView::syncFromState(const PluginState& s) { fxList_.setContext(s.order, selected_, s.bypass); }

void EditView::tick()
{
    const auto meter = processor_.meterSnapshot();
    modPanel_.feed(meter, 1.0 / 30.0);
    for (int i = 0; i < OscPanel::kNumOsc; ++i)
        osc_.setPlayedNote(i, meter.playedNote[i] > 0 ? meter.playedNote[i] : -1);
    const auto state = processor_.getPluginState();
    syncFromState(state);
    feedModulationStripes(*this, state, meter);
    matrix_.refresh();
    modPanel_.ccPanel().refresh(state);
}

void EditView::resized()
{
    constexpr int gap = 8;
    auto area = getLocalBounds();
    // narrow right column at the small sizes so the oscillator sliders keep some bar
    auto right = area.removeFromRight(juce::jlimit(260, 420, area.getWidth() * 3 / 10));
    area.removeFromRight(gap);

    const int listH = std::min(4 * 28, right.getHeight() / 3);
    fxList_.setBounds(right.removeFromTop(listH));
    right.removeFromTop(gap);
    fxPanel_.setBounds(right);

    // Left column, top to bottom: oscillator strips, modulation tabs, matrix. Eight matrix rows and the
    // tab strip always fit; the oscillator strips and the modulation panel have minimum heights and the
    // spacing tightens when the column gets that short (window minimum 900x560).
    const int vGap = area.getHeight() >= 620 ? gap : 5;
    constexpr int minMatrixH = MatrixPanel::kTabHeight + 2 + 8 * MatrixPanel::kRowHeight;
    const int matrixH = juce::jlimit(minMatrixH, 300, area.getHeight() / 4);
    matrix_.setBounds(area.removeFromBottom(matrixH));
    area.removeFromBottom(vGap);
    const int modH = juce::jlimit(ModPanel::kMinHeight, 210, area.getHeight() * 2 / 5);
    modPanel_.setBounds(area.removeFromBottom(modH));
    area.removeFromBottom(vGap);
    osc_.setBounds(area);
}

} // namespace dd::ui
