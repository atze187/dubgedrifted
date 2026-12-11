#include "plugin/ui/EditView.h"
#include <array>
#include "plugin/ui/ParamControls.h"
#include "plugin/ui/PanelLook.h"

namespace dd::ui {

EditView::EditView(DubgedriftedProcessor& processor)
    : processor_(processor), osc_(processor.parameters()), modPanel_(processor.parameters()),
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
    syncFromState();
    startTimerHz(30);
}

EditView::~EditView() { stopTimer(); }

void EditView::syncFromState() { syncFromState(processor_.getPluginState()); }

void EditView::syncFromState(const PluginState& s) { fxList_.setContext(s.order, selected_, s.bypass); }

// A slider shows its stripe while a live slot (switched on, group on, source and destination set) routes
// to its target; the engine meter then holds the modulated value.
void EditView::feedStripes(const PluginState& s, const Engine::Meter& meter)
{
    std::array<bool, static_cast<std::size_t>(Target::Count)> routed{};
    for (std::size_t i = 0; i < s.slots.size(); ++i)
    {
        const ModSlot& m = s.slots[i];
        if (m.on && s.groupOn[i / kSlotsPerGroup] && m.source != Source::None && static_cast<int>(m.target) >= 0
            && static_cast<int>(m.target) < static_cast<int>(Target::Count))
            routed[static_cast<std::size_t>(m.target)] = true;
    }
    forEachParamSlider(*this, [&](ParamSlider& ps) {
        if (const auto t = ps.modTarget())
            ps.setModulation(routed[static_cast<std::size_t>(*t)], meter.targetMod[static_cast<std::size_t>(*t)]);
    });
}

void EditView::tick()
{
    const auto meter = processor_.meterSnapshot();
    modPanel_.feed(meter, 1.0 / 30.0);
    for (int i = 0; i < OscPanel::kNumOsc; ++i)
        osc_.setPlayedNote(i, meter.playedNote[i] > 0 ? meter.playedNote[i] : -1);
    const auto state = processor_.getPluginState();
    syncFromState(state);
    feedStripes(state, meter);
    matrix_.refresh();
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

    // eight rows and the tab strip fit at the default size
    constexpr int minMatrixH = MatrixPanel::kTabHeight + 2 + 8 * MatrixPanel::kRowHeight;
    const int matrixH = juce::jlimit(minMatrixH, 300, area.getHeight() / 4);
    matrix_.setBounds(area.removeFromBottom(matrixH));
    area.removeFromBottom(gap);
    const int modH = juce::jlimit(150, 210, area.getHeight() * 2 / 5);
    modPanel_.setBounds(area.removeFromBottom(modH));
    area.removeFromBottom(gap);
    osc_.setBounds(area);
}

} // namespace dd::ui
