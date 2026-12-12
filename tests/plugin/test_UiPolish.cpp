// Layout and number format polish of the Edit view: nothing overlaps at any window size, sliders print
// units and parse what they print, the effect panel is never empty.
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ParameterLayout.h"
#include "plugin/ui/Editor.h"
#include "plugin/ui/ParamControls.h"
#include "plugin/ui/ParamText.h"

using namespace dd;

namespace {

std::string describe(const juce::Component& c) { return c.getName().toStdString() + " " + c.getBounds().toString().toStdString(); }

float textWidth(const juce::Font& f, const juce::String& t)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText(f, t, 0.0f, 0.0f);
    return ga.getBoundingBox(0, -1, false).getWidth();
}

// Visible direct children of a component.
std::vector<juce::Component*> visibleChildren(juce::Component& c)
{
    std::vector<juce::Component*> v;
    for (auto* k : c.getChildren())
        if (k->isVisible())
            v.push_back(k);
    return v;
}

// Children lie inside the parent and do not overlap each other.
void checkNoOverlap(juce::Component& parent, const char* what, int w, int h)
{
    const auto kids = visibleChildren(parent);
    for (std::size_t i = 0; i < kids.size(); ++i)
    {
        INFO(what << " " << w << "x" << h << ": " << describe(*kids[i]) << " in " << parent.getBounds().toString());
        CHECK(parent.getLocalBounds().contains(kids[i]->getBounds()));
        for (std::size_t j = i + 1; j < kids.size(); ++j)
        {
            INFO("overlaps " << describe(*kids[j]));
            CHECK_FALSE(kids[i]->getBounds().intersects(kids[j]->getBounds()));
        }
    }
}

// A captioned slider: caption above the bar, bar and value box side by side, text readable.
void checkSlider(ui::ParamSlider& ps, int w, int h)
{
    INFO(ps.paramId() << " at " << w << "x" << h << " bounds " << ps.getBounds().toString());
    checkNoOverlap(ps, "param slider", w, h);
    auto& sl = ps.slider();
    const auto layout = sl.getLookAndFeel().getSliderLayout(sl);
    CHECK_FALSE(layout.sliderBounds.intersects(layout.textBoxBounds));
    CHECK(layout.sliderBounds.getWidth() >= 24);
    CHECK(layout.textBoxBounds.getHeight() >= 10);
    CHECK(ps.getHeight() >= ui::ParamSlider::kMinHeight);
    for (auto* k : sl.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(k))
        {
            const auto avail = static_cast<float>(label->getWidth() - label->getBorderSize().getLeftAndRight());
            INFO("label " << label->getWidth() << " border " << label->getBorderSize().getLeftAndRight() << " slider " << sl.getWidth() << " tbw " << sl.getTextBoxWidth());
            for (const double v : {sl.getMinimum(), sl.getMaximum(), sl.getValue()})
                CHECK(textWidth(label->getFont(), sl.getTextFromValue(v)) <= avail);
        }
}

struct EditorRig
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> base{proc.createEditor()};
    ui::Editor& ed = *dynamic_cast<ui::Editor*>(base.get());
};

} // namespace

TEST_CASE("oscillator strips never overlap at any window size", "[ui][layout]")
{
    EditorRig r;
    const std::pair<int, int> sizes[] = {{900, 560}, {1000, 600}, {1200, 760}, {1400, 900}, {1800, 1400}, {900, 1400}, {1800, 560}};
    for (const auto [w, h] : sizes)
    {
        r.ed.setSize(w, h);
        r.ed.setView(ui::Editor::View::Edit);
        auto& osc = r.ed.editView().oscPanel();
        for (int o = 0; o < ui::OscPanel::kNumOsc; ++o) // show the played-note field too
        {
            auto* mode = r.proc.parameters().getParameter("dd.osc" + juce::String(o + 1) + ".mode");
            mode->setValueNotifyingHost(mode->convertTo0to1(1.0f));
        }
        osc.refresh();
        checkNoOverlap(osc, "osc panel", w, h);
        ui::forEachParamSlider(osc, [&](ui::ParamSlider& ps) { checkSlider(ps, w, h); });
        // the strips themselves: each strip's controls stay within an equal share of the panel
        const int share = osc.getHeight() / ui::OscPanel::kNumOsc;
        for (auto* c : osc.getChildren())
            CHECK(c->getHeight() <= share);
    }
}

TEST_CASE("every child of the edit view lies in its parent and siblings do not overlap", "[ui][layout]")
{
    EditorRig r;
    const std::pair<int, int> sizes[] = {{900, 560}, {1200, 760}, {1800, 1400}};
    for (const auto [w, h] : sizes)
    {
        r.ed.setSize(w, h);
        r.ed.setView(ui::Editor::View::Edit);
        auto& ev = r.ed.editView();
        const auto walk = [&](auto&& self, juce::Component& c) -> void {
            if (dynamic_cast<juce::Viewport*>(&c) != nullptr || dynamic_cast<juce::Slider*>(&c) != nullptr
                || dynamic_cast<juce::ComboBox*>(&c) != nullptr || dynamic_cast<juce::Button*>(&c) != nullptr)
                return; // scrolled content / widget internals are not laid out by us
            checkNoOverlap(c, "edit view", w, h);
            for (auto* k : visibleChildren(c))
                self(self, *k);
        };
        // every modulation tab and every effect block, not just the one shown first
        for (int t = 0; t < ui::ModPanel::kNumTabs; ++t)
        {
            ev.modPanel().setTab(static_cast<ui::ModPanel::Tab>(t));
            ui::forEachParamSlider(ev.modPanel(), [&](ui::ParamSlider& ps) {
                if (ps.isVisible())
                    checkSlider(ps, w, h);
            });
            walk(walk, ev);
        }
        for (auto b : {FxBlock::Filter, FxBlock::Texture, FxBlock::Delay, FxBlock::Space})
        {
            ev.fxPanel().showBlock(b);
            ui::forEachParamSlider(ev.fxPanel(), [&](ui::ParamSlider& ps) {
                if (ps.isVisible())
                    checkSlider(ps, w, h);
            });
            walk(walk, ev);
        }
    }
}

TEST_CASE("the effect panel is not empty at creation", "[ui][editview]")
{
    EditorRig r;
    auto& fx = r.ed.editView().fxPanel();
    CHECK(fx.shownBlock() == FxBlock::Filter);
    // and still works without a selection (component API)
    fx.showBlock(std::nullopt);
    CHECK(fx.shownBlock() == std::nullopt);
    ui::FxList list;
    list.setContext(defaultFxOrder(), std::nullopt, {});
}

TEST_CASE("sliders print units and parse what they print", "[ui][text]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    auto& apvts = proc.parameters();
    const auto roundTrip = [&](const char* id, const char* typed, const char* expectedText, double expectedValue) {
        ui::ParamSlider ps(apvts, id, "x");
        auto& sl = ps.slider();
        INFO(id << " typed '" << typed << "'");
        const double v = sl.getValueFromText(typed);
        CHECK(v == Catch::Approx(expectedValue).margin(1.0e-6 + std::abs(expectedValue) * 1.0e-6));
        CHECK(sl.getTextFromValue(v).toStdString() == expectedText);
        // text -> value -> text is stable
        CHECK(sl.getTextFromValue(sl.getValueFromText(sl.getTextFromValue(v))).toStdString() == expectedText);
    };
    roundTrip("dd.filter.cutoff", "850 Hz", "850 Hz", 850.0);
    roundTrip("dd.filter.cutoff", "20 kHz", "20.0 kHz", 20000.0);
    roundTrip("dd.filter.cutoff", "1.5k", "1.50 kHz", 1500.0);
    roundTrip("dd.filter.cutoff", "850", "850 Hz", 850.0);
    roundTrip("dd.osc1.cents", "-25", "-25 ct", -25.0);
    roundTrip("dd.osc2.cents", "+7 ct", "+7 ct", 7.0);
    roundTrip("dd.osc3.semitones", "12", "+12 st", 12.0);
    roundTrip("dd.osc1.level", "40", "40 %", 0.4);
    roundTrip("dd.osc1.level", "75 %", "75 %", 0.75);
    roundTrip("dd.osc1.shape", "-50", "-50 %", -0.5);
    roundTrip("dd.osc1.shape", "50", "+50 %", 0.5);
    roundTrip("dd.output.volume", "-6", "-6.0 dB", -6.0);
    roundTrip("dd.output.volume", "-3.5 dB", "-3.5 dB", -3.5);
    roundTrip("dd.output.pan", "L40", "L40", -0.4);
    roundTrip("dd.output.pan", "r25", "R25", 0.25);
    roundTrip("dd.output.pan", "C", "C", 0.0);
    roundTrip("dd.osc4.pan", "-30", "L30", -0.3);
    roundTrip("dd.output.width", "150", "150 %", 1.5);
    roundTrip("dd.delay.time", "250 ms", "250 ms", 0.25);
    roundTrip("dd.delay.time", "1.5 s", "1.50 s", 1.5);
    roundTrip("dd.env.attack", "2", "2.00 s", 2.0);
    roundTrip("dd.reverb.decay", "12", "12.0 s", 12.0);
    roundTrip("dd.lfo1.rate", "0.5 Hz", "0.500 Hz", 0.5);
    roundTrip("dd.lfo1.rate", "5", "5.00 Hz", 5.0);
    roundTrip("dd.filter.resonance", "0.35", "0.35", 0.35);
    roundTrip("dd.texture.bitDepth", "8", "8.0 bit", 8.0);
    roundTrip("dd.shimmer.pitch", "12", "+12.0 st", 12.0);

    SECTION("defaults read well and nothing prints five decimals")
    {
        for (const auto& id : parameterIds())
        {
            auto* p = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(id));
            if (p == nullptr || dynamic_cast<juce::AudioParameterFloat*>(p) == nullptr || id.startsWith("dd.mod."))
                continue;
            ui::ParamSlider ps(apvts, id, "x");
            const auto text = ps.slider().getTextFromValue(ps.slider().getValue());
            INFO(id << " -> " << text);
            CHECK(text.length() <= 9);
            CHECK(text.upToFirstOccurrenceOf(" ", false, false).fromFirstOccurrenceOf(".", false, false).length() <= 3);
        }
    }

    SECTION("text without a number keeps the value")
    {
        ui::ParamSlider ps(apvts, "dd.filter.cutoff", "x");
        ps.slider().setValue(900.0, juce::dontSendNotification);
        CHECK(ps.slider().getValueFromText("abc") == Catch::Approx(900.0));
    }

    SECTION("the slot amount keeps its own text")
    {
        // untouched by the slider kinds: only ParamSlider applies them
        CHECK(ui::displayKindFor("dd.mod.slot1.amount", "") == ui::DisplayKind::Plain);
    }
}
