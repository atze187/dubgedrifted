#pragma once
#include <memory>
#include <juce_audio_processors/juce_audio_processors.h>

namespace dd::trace {

// Opt-in diagnostic trace for host problems (docs/host-test-checklist.md, "Diagnose: DD_TRACE_UI=1").
// Active only when the environment variable DD_TRACE_UI=1 is set when the plugin loads (read once).
// Otherwise enabled() is a single flag check and nothing is written. Lines go to
// <temp dir>/dubgedrifted-ui-trace.log (append): "<ms> [<thread>] <text>".
// Never call log() from the audio thread (it locks and does file I/O); ParamTrace drops calls that
// do not come from the message thread.
bool enabled() noexcept;
void log(const juce::String& text);
// First line of a session: plugin version, host name and process id (once per process).
void logHeader(const juce::String& pluginVersion);

// Tests: override the env var and the log path (an empty File restores the default path).
void setEnabledForTest(bool on);
void setLogPathForTest(const juce::File& file);
juce::File defaultLogFile();

// Logs gesture begin/end and value changes of every parameter of a processor (message thread only;
// events the host delivers on the audio thread are not logged).
class ParamTrace final : private juce::AudioProcessorParameter::Listener
{
public:
    explicit ParamTrace(juce::AudioProcessor& p);
    ~ParamTrace() override;

private:
    void parameterValueChanged(int index, float value) override;
    void parameterGestureChanged(int index, bool starting) override;
    juce::String idOf(int index) const;
    juce::AudioProcessor& proc_;
};

} // namespace dd::trace
