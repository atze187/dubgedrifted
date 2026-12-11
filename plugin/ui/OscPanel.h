#pragma once
#include <algorithm>
#include <array>
#include <memory>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/ui/ParamControls.h"

namespace dd::ui {

// The four oscillator strips. Per strip: waveform, mode (AUTO/MIDI/BOTH), mute, pitch readout
// (semitones, cents, note name relative to the global Root), the currently played note (MIDI/BOTH,
// when the owner supplies it), and sliders for pitch, fine, shape, level, pan and phase offset
// (parameter "width"). Everything binds to the processor's parameters. refresh() updates the
// readouts and the mode buttons from the parameters (a 30 Hz timer calls it).
class OscPanel final : public juce::Component, private juce::Timer
{
public:
    static constexpr int kNumOsc = 4;

    explicit OscPanel(juce::AudioProcessorValueTreeState& apvts);
    ~OscPanel() override;

    // "C-1" .. "G9" for MIDI notes 0..127 (60 = C4, so the default Root 48 is C3).
    static juce::String noteName(int midiNote);

    juce::TextButton& modeButton(int osc, int mode) { return *strips_[idx(osc)].mode[idx(mode)]; }
    // "+1 st -25 ct" and the note name of root + semitones + cents ("-" outside the MIDI range).
    juce::String pitchText(int osc) const;
    juce::String noteText(int osc) const;
    // Played note of the strip (MIDI/BOTH only), empty otherwise or without data.
    juce::String playedText(int osc) const;
    // Note shown for MIDI/BOTH strips; < 0 clears it.
    void setPlayedNote(int osc, int midiNote);
    void refresh();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    static std::size_t idx(int i) { return static_cast<std::size_t>(std::clamp(i, 0, 3)); }
    void timerCallback() override { refresh(); }
    float value(const juce::String& id) const;

    struct Strip
    {
        juce::Label name, pitch, note, played;
        std::unique_ptr<ParamCombo> wave;
        std::array<std::unique_ptr<juce::TextButton>, 3> mode;
        std::unique_ptr<juce::ParameterAttachment> modeAttachment;
        std::unique_ptr<ParamToggle> mute;
        std::array<std::unique_ptr<ParamSlider>, 6> sliders; // pitch, fine, shape, level, pan, phase
        int playedNote = -1;
    };

    juce::AudioProcessorValueTreeState& apvts_;
    std::array<Strip, kNumOsc> strips_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OscPanel)
};

} // namespace dd::ui
