// Parameter controls driven by real mouse events through a desktop window (ComponentPeer::handleMouseEvent),
// the way the OS delivers them: every control must take any number of changes, and every slider drag must open
// and close exactly one host gesture (beginChangeGesture/endChangeGesture -> VST3 beginEdit/endEdit), also when
// the mouse is released outside the slider or over the tooltip, with the editor opened before any audio or
// while audio runs, and after a preset load. Windows only: it needs a real window and JUCE's own message pump.
#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_WINDOWS
#include <algorithm>
#include <memory>
#include <optional>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "plugin/DubgedriftedProcessor.h"
#include "plugin/ui/Editor.h"
#include "plugin/ui/EditView.h"
#include "plugin/ui/FxPanel.h"
#include "plugin/ui/ParamControls.h"
#include "plugin/ui/PerformanceView.h"
#include "plugin/UiTrace.h"
#include "PluginTestUtil.h"

// JUCE's message pump (juce_events); MessageManager::runDispatchLoopUntil needs modal loops.
namespace juce::detail {
bool dispatchNextMessageOnSystemQueue(bool returnIfNoPendingMessages);
}

using namespace dd;

namespace {

struct GestureLog final : juce::AudioProcessorParameter::Listener
{
    int begins = 0, ends = 0, open = 0, maxOpen = 0;
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int, bool starting) override
    {
        (starting ? begins : ends) += 1;
        open += starting ? 1 : -1;
        maxOpen = std::max(maxOpen, open);
    }
};

// Runs the message loop (timers, async updates, repaints) for about ms milliseconds.
void pump(int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(ms);
    while (juce::Time::getMillisecondCounter() < end)
        if (!juce::detail::dispatchNextMessageOnSystemQueue(true))
            juce::Thread::sleep(1);
}

// Sends mouse events to a top-level window as the OS would.
class Mouse
{
public:
    explicit Mouse(juce::Component& window) : window_(window) {}

    // Simulates a key held on the real keyboard: JUCE's global modifier state shows it before every event.
    void holdOnKeyboard(juce::ModifierKeys keys) { keyboard_ = keys; }
    void move(juce::Point<float> p) { send(p, {}); }
    void down(juce::Point<float> p) { send(p, juce::ModifierKeys::leftButtonModifier); } // also: drag to p
    void up(juce::Point<float> p) { send(p, {}); }
    void click(juce::Point<float> p)
    {
        move(p);
        down(p);
        up(p);
    }
    // A point of c (its local coordinates) in the window.
    juce::Point<float> at(juce::Component& c, juce::Point<float> local) const { return window_.getLocalPoint(&c, local); }

private:
    void send(juce::Point<float> p, juce::ModifierKeys mods)
    {
        auto* peer = window_.getPeer();
        REQUIRE(peer != nullptr);
        if (keyboard_)
            juce::ModifierKeys::currentModifiers = *keyboard_;
        // JUCE takes only the buttons from mods; the keys come from this global, which mirrors the real keyboard.
        // Ctrl or Alt held by whoever uses the machine would switch sliders to velocity drag or reset them.
        juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
        t_ = std::max(t_ + 30, juce::Time::currentTimeMillis()); // real time: no accidental double clicks
        peer->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, p, mods,
                               juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, t_);
    }

    juce::Component& window_;
    std::optional<juce::ModifierKeys> keyboard_;
    juce::int64 t_ = juce::Time::currentTimeMillis();
};

// Point at proportion f along the bar of the slider, in the window.
juce::Point<float> onBar(Mouse& m, juce::Slider& s, float f)
{
    const auto bar = s.getLookAndFeel().getSliderLayout(s).sliderBounds.toFloat();
    return m.at(s, {bar.getX() + f * bar.getWidth(), bar.getCentreY()});
}

enum class Audio { None, BeforeEditor, AfterEditor };
enum class Release { OnBar, Outside, OverTooltip };

struct Window
{
    juce::ScopedJuceInitialiser_GUI gui;
    DubgedriftedProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed;
    ui::Editor* editor = nullptr;
    juce::Component frame; // the host's window (like the VST3 wrapper's content component)
    Mouse mouse{frame};
    bool audio = false;

    explicit Window(Audio a = Audio::None, float scale = 1.0f)
    {
        if (a == Audio::BeforeEditor)
            startAudio();
        ed.reset(proc.createEditor());
        editor = dynamic_cast<ui::Editor*>(ed.get());
        REQUIRE(editor != nullptr);
        editor->setScaleFactor(scale);
        frame.addAndMakeVisible(*editor);
        frame.setBounds(editor->getBoundsInParent());
        frame.setTopLeftPosition(-20000, -20000); // off every screen: the real cursor never reaches it
        frame.addToDesktop(0);
        frame.setVisible(true);
        if (a == Audio::AfterEditor)
            startAudio();
        idle(100);
    }
    ~Window()
    {
        frame.removeFromDesktop();
        ed.reset();
        pump(20);
    }

    void startAudio()
    {
        proc.prepareToPlay(48000.0, 256);
        audio = true;
        idle(60);
    }
    // Lets the timers run; with audio on, renders blocks in between (the host's process calls).
    void idle(int ms)
    {
        for (int t = 0; t < ms; t += 20)
        {
            if (audio)
            {
                juce::AudioBuffer<float> buf(2, 256);
                juce::MidiBuffer midi;
                proc.processBlock(buf, midi);
            }
            pump(20);
        }
    }

    // Drags the slider from its middle to 25 %, 75 % and 40 %: every drag must land (when released on the bar)
    // and open and close exactly one gesture.
    void dragThrice(ui::ParamSlider& ps, Release release = Release::OnBar)
    {
        auto& s = ps.slider();
        auto* param = proc.parameters().getParameter(ps.paramId());
        GestureLog log;
        param->addListener(&log);
        int n = 0;
        for (const float f : {0.25f, 0.75f, 0.4f})
        {
            ++n;
            const auto from = onBar(mouse, s, 0.5f), to = onBar(mouse, s, f);
            mouse.move(from);
            mouse.down(from);
            mouse.down(to);
            auto end = to;
            if (release == Release::Outside) // on along the bar's row, past the window's edge
                end = {f < 0.5f ? -40.0f : static_cast<float>(frame.getWidth() + 40), to.y};
            if (release == Release::OverTooltip)
            {
                // a tooltip shows next to the cursor; the button goes up over it
                auto& tw = editor->tooltipWindow();
                tw.displayTip(frame.localPointToGlobal(to).roundToInt(), ps.getTooltip());
                REQUIRE(tw.isVisible());
                end = frame.getLocalArea(editor, tw.getBounds().toFloat()).getCentre();
                REQUIRE(frame.getComponentAt(end.roundToInt()) == &tw);
            }
            mouse.down(end);
            mouse.up(end);
            idle(150);
            INFO(ps.paramId() << " drag " << n << " to " << f);
            if (release == Release::OnBar)
            {
                CHECK(s.valueToProportionOfLength(s.getValue()) == Catch::Approx(f).margin(0.02));
                CHECK(param->getValue() == Catch::Approx(s.valueToProportionOfLength(s.getValue())).margin(0.02));
            }
            CHECK(log.begins == n);
            CHECK(log.ends == n);
            CHECK(log.maxOpen == 1);
            CHECK_FALSE(s.isMouseButtonDown());
            editor->tooltipWindow().hideTip();
        }
        param->removeListener(&log);
    }

    ui::ParamSlider& perfSlider(const char* id)
    {
        auto* ps = editor->performanceView().sliderFor(id);
        REQUIRE(ps != nullptr);
        return *ps;
    }
};

const char* const kPerfIds[] = {"dd.output.volume", "dd.delay.feedback", "dd.reverb.mix", "dd.shimmer.mix",
                                "dd.filter.cutoff"};

} // namespace

TEST_CASE("performance sliders take every drag with one gesture each", "[ui][mouse]")
{
    const auto audio = GENERATE(Audio::None, Audio::BeforeEditor, Audio::AfterEditor);
    const float scale = GENERATE(1.0f, 1.5f);
    Window w(audio, scale);
    w.editor->setView(ui::Editor::View::Performance);
    w.idle(100);
    REQUIRE(w.editor->performanceView().isTimerRunning());
    for (const char* id : kPerfIds)
        w.dragThrice(w.perfSlider(id));
}

TEST_CASE("the UI trace records the gestures of a real slider drag", "[ui][mouse][trace]")
{
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dd-trace-test-drag.log");
    file.deleteFile();
    trace::setLogPathForTest(file);
    trace::setEnabledForTest(true);
    {
        Window w(Audio::BeforeEditor);
        w.editor->setView(ui::Editor::View::Performance);
        w.idle(100);
        w.dragThrice(w.perfSlider("dd.filter.cutoff"));
    }
    trace::setEnabledForTest(false);
    trace::setLogPathForTest({});
    const auto text = file.loadFileAsString();
    file.deleteFile();
    CHECK(text.contains("editor created"));
    CHECK(text.contains("param gesture begin dd.filter.cutoff"));
    CHECK(text.contains("param gesture end dd.filter.cutoff"));
    CHECK(text.contains("param value dd.filter.cutoff"));
    CHECK(text.contains("slider dragStarted dd.filter.cutoff"));
    CHECK(text.contains("slider dragEnded dd.filter.cutoff"));
    CHECK(text.contains("slider mouseDown dd.filter.cutoff"));
    CHECK(text.contains("slider mouseUp dd.filter.cutoff"));
    CHECK(text.contains("editor destroyed"));
    CHECK(text.indexOfIgnoreCase("param gesture begin") < text.indexOfIgnoreCase("param gesture end"));
}

TEST_CASE("a slider gesture ends when the button goes up outside the slider or over the tooltip", "[ui][mouse]")
{
    const auto release = GENERATE(Release::Outside, Release::OverTooltip);
    Window w(Audio::BeforeEditor);
    w.editor->setView(ui::Editor::View::Performance);
    w.idle(100);
    for (const char* id : kPerfIds)
        w.dragThrice(w.perfSlider(id), release);
    w.dragThrice(w.perfSlider("dd.output.volume")); // and the bar still follows the mouse afterwards
}

TEST_CASE("sliders keep working after a value box click and after a preset load", "[ui][mouse]")
{
    Window w(Audio::BeforeEditor);
    w.editor->setView(ui::Editor::View::Performance);
    w.idle(100);
    auto& ps = w.perfSlider("dd.reverb.mix");
    w.dragThrice(ps);

    // a click on the value box opens its text editor and is no gesture
    juce::Label* box = nullptr;
    for (auto* c : ps.slider().getChildren())
        if (auto* l = dynamic_cast<juce::Label*>(c))
            box = l;
    REQUIRE(box != nullptr);
    auto* param = w.proc.parameters().getParameter("dd.reverb.mix");
    GestureLog log;
    param->addListener(&log);
    w.mouse.click(w.mouse.at(*box, box->getLocalBounds().getCentre().toFloat()));
    w.idle(100);
    CHECK(log.begins == log.ends);
    CHECK(log.open == 0);
    param->removeListener(&log);
    w.dragThrice(ps);

    Preset preset;
    preset.name = "Other";
    w.proc.loadPreset(preset, "Test");
    w.idle(300);
    for (const char* id : kPerfIds)
        w.dragThrice(w.perfSlider(id));
}

TEST_CASE("performance toggle and bypass buttons take every click", "[ui][mouse]")
{
    Window w(Audio::BeforeEditor);
    w.editor->setView(ui::Editor::View::Performance);
    w.idle(100);
    auto& pv = w.editor->performanceView();

    auto& freeze = pv.freezeToggle();
    auto* freezeParam = w.proc.parameters().getParameter("dd.reverb.freeze");
    GestureLog log;
    freezeParam->addListener(&log);
    for (int i = 0; i < 3; ++i)
    {
        const bool before = freeze.getToggleState();
        w.mouse.click(w.mouse.at(freeze, freeze.getLocalBounds().getCentre().toFloat()));
        w.idle(200);
        INFO("freeze click " << i);
        CHECK(freeze.getToggleState() != before);
        CHECK((freezeParam->getValue() > 0.5f) == freeze.getToggleState());
        CHECK(log.begins == i + 1);
        CHECK(log.open == 0);
    }
    freezeParam->removeListener(&log);

    auto& bypass = pv.bypassButton(FxBlock::Delay);
    for (int i = 0; i < 3; ++i)
    {
        const bool before = w.proc.getPluginState().bypass[static_cast<std::size_t>(FxBlock::Delay)];
        w.mouse.click(w.mouse.at(bypass, bypass.getLocalBounds().getCentre().toFloat()));
        w.idle(200);
        INFO("bypass click " << i);
        CHECK(w.proc.getPluginState().bypass[static_cast<std::size_t>(FxBlock::Delay)] != before);
    }
}

TEST_CASE("synthetic drags ignore modifier keys held on the real keyboard", "[ui][mouse]")
{
    // JUCE takes the keyboard modifiers of a mouse event from a global that mirrors the real keyboard. With Ctrl or
    // Alt a slider drags in velocity mode, so without isolation these tests fail whenever somebody types meanwhile.
    const auto held = GENERATE(juce::ModifierKeys::ctrlModifier, juce::ModifierKeys::altModifier);
    Window w(Audio::BeforeEditor);
    w.editor->setView(ui::Editor::View::Performance);
    w.idle(100);
    INFO((held == juce::ModifierKeys::ctrlModifier ? "Ctrl held" : "Alt held"));
    w.mouse.holdOnKeyboard(juce::ModifierKeys(held));
    w.dragThrice(w.perfSlider("dd.output.volume"));
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
}

TEST_CASE("edit view sliders take every drag with one gesture each", "[ui][mouse]")
{
    Window w(Audio::BeforeEditor);
    auto& fx = w.editor->editView().fxPanel();
    for (int i = 0; i < 3; ++i)
    {
        auto* ps = dynamic_cast<ui::ParamSlider*>(fx.outputSlider(i).getParentComponent());
        REQUIRE(ps != nullptr);
        w.dragThrice(*ps);
    }
}
#endif
