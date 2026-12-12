#include "plugin/UiTrace.h"
#include <atomic>
#include <cstdint>
#include <mutex>
#if JUCE_WINDOWS
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace dd::trace {
namespace {

bool envOn() { return juce::SystemStats::getEnvironmentVariable("DD_TRACE_UI", {}).startsWith("1"); }

std::atomic<bool>& flag()
{
    static std::atomic<bool> f{envOn()};
    return f;
}

struct Sink
{
    std::mutex m;
    juce::File path;
    std::unique_ptr<juce::FileOutputStream> out;
    bool headerDone = false;
};

Sink& sink()
{
    static Sink s;
    return s;
}

int currentPid()
{
#if JUCE_WINDOWS
    return static_cast<int>(::GetCurrentProcessId());
#else
    return static_cast<int>(::getpid());
#endif
}

juce::String threadTag()
{
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
        && juce::MessageManager::getInstanceWithoutCreating()->isThisTheMessageThread())
        return "msg";
    if (auto* t = juce::Thread::getCurrentThread())
        return t->getThreadName();
    return "t" + juce::String::toHexString(static_cast<juce::int64>(reinterpret_cast<std::uintptr_t>(juce::Thread::getCurrentThreadId())));
}

} // namespace

bool enabled() noexcept { return flag().load(std::memory_order_relaxed); }

juce::File defaultLogFile()
{
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dubgedrifted-ui-trace.log");
}

void log(const juce::String& text)
{
    if (!enabled())
        return;
    const auto line = juce::String(juce::Time::getMillisecondCounterHiRes(), 3) + " [" + threadTag() + "] " + text + "\n";
    auto& s = sink();
    const std::lock_guard<std::mutex> lock(s.m);
    if (s.out == nullptr)
    {
        if (s.path == juce::File())
            s.path = defaultLogFile();
        s.out = std::make_unique<juce::FileOutputStream>(s.path);
        if (s.out->failedToOpen())
        {
            s.out.reset();
            return;
        }
        s.out->setPosition(s.out->getFile().getSize()); // append
    }
    s.out->write(line.toRawUTF8(), line.getNumBytesAsUTF8());
    s.out->flush();
}

void logHeader(const juce::String& pluginVersion)
{
    if (!enabled())
        return;
    auto& s = sink();
    {
        const std::lock_guard<std::mutex> lock(s.m);
        if (s.headerDone)
            return;
        s.headerDone = true;
    }
    log("header: dubgedrifted " + pluginVersion + ", host \"" + juce::PluginHostType().getHostDescription() + "\", pid "
        + juce::String(currentPid()));
}

void setEnabledForTest(bool on)
{
    flag().store(on);
    if (on)
        return;
    auto& s = sink();
    const std::lock_guard<std::mutex> lock(s.m);
    s.out.reset();
    s.headerDone = false;
}

void setLogPathForTest(const juce::File& file)
{
    auto& s = sink();
    const std::lock_guard<std::mutex> lock(s.m);
    s.out.reset();
    s.path = file;
    s.headerDone = false;
}

ParamTrace::ParamTrace(juce::AudioProcessor& p) : proc_(p)
{
    for (auto* prm : proc_.getParameters())
        prm->addListener(this);
}

ParamTrace::~ParamTrace()
{
    for (auto* prm : proc_.getParameters())
        prm->removeListener(this);
}

juce::String ParamTrace::idOf(int index) const
{
    const auto& params = proc_.getParameters();
    if (index < 0 || index >= params.size())
        return "#" + juce::String(index);
    if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(params[index]))
        return withId->paramID;
    return params[index]->getName(64);
}

void ParamTrace::parameterValueChanged(int index, float value)
{
    if (!juce::MessageManager::existsAndIsCurrentThread())
        return; // never from the audio thread
    log("param value " + idOf(index) + " = " + juce::String(value, 5));
}

void ParamTrace::parameterGestureChanged(int index, bool starting)
{
    if (!juce::MessageManager::existsAndIsCurrentThread())
        return;
    log(juce::String("param gesture ") + (starting ? "begin " : "end ") + idOf(index));
}

} // namespace dd::trace
