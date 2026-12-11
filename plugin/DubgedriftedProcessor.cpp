#include "plugin/DubgedriftedProcessor.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include "plugin/ui/Editor.h"

namespace dd {

namespace {

const juce::Identifier kRootType{"Dubgedrifted"};
const juce::Identifier kParamsType{"Parameters"};
const juce::Identifier kVersion{"version"};
const juce::Identifier kParamId{"id"};
const juce::Identifier kParamValue{"value"};

std::uint32_t freshSeed()
{
    auto& r = juce::Random::getSystemRandom();
    const auto hi = static_cast<std::uint32_t>(r.nextInt(65536));
    const auto lo = static_cast<std::uint32_t>(r.nextInt(65536));
    return (hi << 16) | lo;
}

// Endlicher Parameterwert aus dem gespeicherten Baum; sonst nullopt (-> Standardwert).
std::optional<double> storedValue(const juce::var& v)
{
    double d = 0.0;
    if (v.isDouble() || v.isInt() || v.isInt64() || v.isBool())
        d = static_cast<double>(v);
    else if (v.isString())
    {
        const std::string s = v.toString().trim().toStdString();
        if (s.empty() || s.size() > 64)
            return std::nullopt;
        char* end = nullptr;
        d = std::strtod(s.c_str(), &end);
        if (end != s.c_str() + s.size())
            return std::nullopt;
    }
    else
        return std::nullopt;
    if (!std::isfinite(d))
        return std::nullopt;
    return d;
}

float unit(int v) { return static_cast<float>(v & 0x7f) / 127.0f; }

} // namespace

DubgedriftedProcessor::DubgedriftedProcessor()
    : juce::AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, kParamsType, createLayout()),
      cache_(apvts_)
{
    for (auto& m : meter_)
        m.store(0.0f, std::memory_order_relaxed);
    const juce::ScopedLock sl(stateLock_);
    publishLocked(false);
}

// ---------------------------------------------------------------------------------------------
// Übergabe Message -> Audio

void DubgedriftedProcessor::publishLocked(bool reseed)
{
    ++generation_;
    Published& w = handoff_.writeBuffer();
    w.state = state_;
    w.generation = generation_;
    handoff_.publish();
    if (reseed)
        pendingReseed_.store(true, std::memory_order_release); // nach publish: der Audio-Thread sieht den Zustand
}

void DubgedriftedProcessor::syncLearnedLocked()
{
    const std::uint64_t v = learnResult_.exchange(0, std::memory_order_acq_rel);
    if ((v >> 63) == 0)
        return;
    if (((v >> 56) & 0x7fu) != (generation_ & 0x7fu))
        return; // der Zustand wurde seitdem ersetzt: das Ergebnis gehört zu einem alten Stand
    bool changed = false;
    for (int s = 0; s < kNumCcAssignments; ++s)
    {
        const int cc = static_cast<int>((v >> (7 * s)) & 0x7fu);
        auto& dst = state_.ccAssignments[static_cast<std::size_t>(s)];
        changed = changed || dst != cc;
        dst = cc;
    }
    if (changed)
        publishLocked(false);
}

PluginState DubgedriftedProcessor::getPluginState()
{
    const juce::ScopedLock sl(stateLock_);
    syncLearnedLocked();
    return state_;
}

void DubgedriftedProcessor::setPluginState(const PluginState& s)
{
    const juce::ScopedLock sl(stateLock_);
    const auto ccBefore = state_.ccAssignments;
    syncLearnedLocked();
    PluginState next = sanitize(s);
    if (next.ccAssignments == ccBefore)
        next.ccAssignments = state_.ccAssignments; // unverändert bearbeitet: gelernte CCs bleiben
    const bool reseed = next.seed != state_.seed;
    state_ = std::move(next);
    publishLocked(reseed);
}

void DubgedriftedProcessor::setFxOrder(const FxOrder& order)
{
    const juce::ScopedLock sl(stateLock_);
    syncLearnedLocked();
    state_.order = isValidFxOrder(order) ? order : defaultFxOrder();
    publishLocked(false);
}

void DubgedriftedProcessor::setFxBypass(FxBlock block, bool bypassed)
{
    const juce::ScopedLock sl(stateLock_);
    syncLearnedLocked();
    state_.bypass[static_cast<std::size_t>(block)] = bypassed;
    publishLocked(false);
}

void DubgedriftedProcessor::setSlot(int slot, const ModSlot& s)
{
    if (slot < 0 || slot >= kNumSlots)
        return;
    PluginState tmp;
    tmp.slots[0] = s;
    const ModSlot clean = sanitize(std::move(tmp)).slots[0];
    const juce::ScopedLock sl(stateLock_);
    syncLearnedLocked();
    state_.slots[static_cast<std::size_t>(slot)] = clean;
    publishLocked(false);
}

void DubgedriftedProcessor::setGroupOn(int group, bool on)
{
    if (group < 0 || group >= 4)
        return;
    const juce::ScopedLock sl(stateLock_);
    syncLearnedLocked();
    state_.groupOn[static_cast<std::size_t>(group)] = on;
    publishLocked(false);
}

void DubgedriftedProcessor::setGroupName(int group, const juce::String& name)
{
    if (group < 0 || group >= 4)
        return;
    PluginState tmp;
    tmp.groupNames[static_cast<std::size_t>(group)] = name;
    const juce::String clean = sanitize(std::move(tmp)).groupNames[static_cast<std::size_t>(group)];
    const juce::ScopedLock sl(stateLock_);
    syncLearnedLocked();
    state_.groupNames[static_cast<std::size_t>(group)] = clean;
    publishLocked(false);
}

void DubgedriftedProcessor::requestLearn(int slot)
{
    if (slot >= 0 && slot < kNumCcAssignments)
        learnRequest_.store(slot, std::memory_order_release);
}

Engine::Meter DubgedriftedProcessor::meterSnapshot() const
{
    Engine::Meter m{};
    std::size_t k = 0;
    for (float& v : m.lfo)
        v = meter_[k++].load(std::memory_order_relaxed);
    for (float& v : m.drift)
        v = meter_[k++].load(std::memory_order_relaxed);
    for (float& v : m.random)
        v = meter_[k++].load(std::memory_order_relaxed);
    m.envelope = meter_[k].load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < 4; ++i)
        m.playedNote[i] = playedNote_[i].load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < targetMod_.size(); ++i)
        m.targetMod[i] = targetMod_[i].load(std::memory_order_relaxed);
    return m;
}

// ---------------------------------------------------------------------------------------------
// Audio-Seite

void DubgedriftedProcessor::consumeState()
{
    if (!handoff_.consume())
        return;
    const Published& p = handoff_.readBuffer();
    if (p.generation != audioGeneration_)
    {
        audioGeneration_ = p.generation;
        ccAudio_ = p.state.ccAssignments;
    }
}

void DubgedriftedProcessor::buildParams()
{
    applyPluginState(handoff_.readBuffer().state, params_);
    params_.ccAssign = ccAudio_;
    cache_.read(params_);
}

void DubgedriftedProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate > 0.0) ? sampleRate : 48000.0;
    pendingReseed_.exchange(false, std::memory_order_acq_rel); // prepare startet ohnehin mit dem Seed
    consumeState();
    buildParams();
    // setParams vor prepare: die Engine übernimmt Seed, CC-Zuweisungen, Bypass und Reihenfolge
    // ohne Überblendung (Engine::prepare setzt die CC-Zuweisungen zurück und wendet sie neu an).
    engine_.setParams(params_);
    engine_.prepare(sampleRate_, std::max(1, samplesPerBlock));
    learnSlot_ = -1;
    bypassed_ = false;
    cpuSmoothed_ = 0.0f;
    cpuLoad_.store(0.0f, std::memory_order_relaxed);
    publishMeter();
}

void DubgedriftedProcessor::releaseResources() {}

bool DubgedriftedProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet().isDisabled();
}

void DubgedriftedProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto started = std::chrono::steady_clock::now();
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    bypassed_ = false;

    // Zuerst die Neustart-Fahne, dann der Zustand: publish() lag vor dem Setzen der Fahne.
    const bool reseed = pendingReseed_.exchange(false, std::memory_order_acq_rel);
    consumeState();
    buildParams();
    // Jeder Block: setParams ist billig (Kopie der Parameter, Änderungserkennung in der Engine).
    engine_.setParams(params_);
    if (reseed)
        engine_.reseed(handoff_.readBuffer().state.seed); // geladener Zustand: Neustart ohne Allokation

    const int learn = learnRequest_.exchange(-1, std::memory_order_acq_rel);
    if (learn >= 0 && learn < kNumCcAssignments)
    {
        engine_.startCcLearn(learn);
        learnSlot_ = learn;
    }

    const HostPosition host = readHostPosition(getPlayHead());

    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = std::clamp(meta.samplePosition, 0, n);
        if (at > pos)
        {
            renderRange(buffer, pos, at - pos, host);
            pos = at;
        }
        handleMidi(meta.data, meta.numBytes);
    }
    if (pos < n)
        renderRange(buffer, pos, n - pos, host);

    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, n);

    finishLearnIfDone();
    if (buffer.getNumChannels() >= 1 && n > 0)
        scope_.push(buffer.getReadPointer(0), buffer.getNumChannels() >= 2 ? buffer.getReadPointer(1) : nullptr, n);
    publishMeter();
    publishCpuLoad(started, n);
}

void DubgedriftedProcessor::publishCpuLoad(std::chrono::steady_clock::time_point started, int numSamples)
{
    if (numSamples <= 0)
        return;
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    const double budget = static_cast<double>(numSamples) / sampleRate_;
    const float now = static_cast<float>(std::clamp(100.0 * elapsed / budget, 0.0, 100.0));
    // Rascher Anstieg, langsamer Abfall: Spitzen bleiben sichtbar, die Zahl flackert nicht.
    constexpr float kRise = 0.5f, kFall = 0.1f;
    cpuSmoothed_ += (now - cpuSmoothed_) * (now > cpuSmoothed_ ? kRise : kFall);
    cpuLoad_.store(cpuSmoothed_, std::memory_order_relaxed);
}

void DubgedriftedProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (!bypassed_)
    {
        engine_.allNotesOff(); // ein Note-Off im Bypass ginge sonst verloren (hängende Note)
        bypassed_ = true;
    }
    buffer.clear();
}

void DubgedriftedProcessor::renderRange(juce::AudioBuffer<float>& buffer, int start, int length, const HostPosition& host)
{
    const int channels = buffer.getNumChannels();
    if (channels >= 2)
    {
        engine_.process(buffer.getWritePointer(0, start), buffer.getWritePointer(1, start), length,
                        hostTimeAt(host, start, sampleRate_));
        return;
    }
    // Weniger als zwei Kanäle (vom Layout ausgeschlossen, aber robust): in Stücken über den Scratch.
    int done = 0;
    while (done < length)
    {
        const int m = std::min(length - done, static_cast<int>(scratchL_.size()));
        engine_.process(scratchL_.data(), scratchR_.data(), m, hostTimeAt(host, start + done, sampleRate_));
        if (channels == 1)
            buffer.copyFrom(0, start + done, scratchL_.data(), m);
        done += m;
    }
}

void DubgedriftedProcessor::handleMidi(const std::uint8_t* data, int size)
{
    if (data == nullptr || size < 1)
        return;
    const int status = data[0] & 0xf0;
    const int d1 = size > 1 ? (data[1] & 0x7f) : 0;
    const int d2 = size > 2 ? (data[2] & 0x7f) : 0;
    switch (status)
    {
    case 0x90:
        if (size < 3)
            return;
        if (d2 == 0)
            engine_.noteOff(d1, 0.0f); // Note On mit Velocity 0 = Note Off
        else
            engine_.noteOn(d1, unit(d2));
        break;
    case 0x80:
        if (size < 3)
            return;
        engine_.noteOff(d1, unit(d2));
        break;
    case 0xb0:
        if (size < 3)
            return;
        if (d1 == 120 || d1 == 123)
        {
            engine_.allNotesOff(); // All Sound Off / All Notes Off
            break;
        }
        engine_.controlChange(d1, unit(d2));
        finishLearnIfDone();
        break;
    case 0xe0:
    {
        if (size < 3)
            return;
        const int v = (d2 << 7) | d1;
        const float bend = v >= 8192 ? static_cast<float>(v - 8192) / 8191.0f : static_cast<float>(v - 8192) / 8192.0f;
        engine_.pitchBend(std::clamp(bend, -1.0f, 1.0f));
        break;
    }
    case 0xd0:
        if (size < 2)
            return;
        engine_.aftertouch(unit(d1));
        break;
    case 0xa0:
        if (size < 3)
            return;
        engine_.aftertouch(unit(d2)); // Poly Aftertouch wirkt global (spec 2)
        break;
    default:
        break;
    }
}

void DubgedriftedProcessor::finishLearnIfDone()
{
    if (learnSlot_ < 0 || engine_.isCcLearning(learnSlot_))
        return;
    learnSlot_ = -1;
    std::uint64_t packed = (1ull << 63) | (static_cast<std::uint64_t>(audioGeneration_ & 0x7fu) << 56);
    for (int s = 0; s < kNumCcAssignments; ++s)
    {
        const int cc = engine_.ccAssignment(s);
        ccAudio_[static_cast<std::size_t>(s)] = cc;
        packed |= static_cast<std::uint64_t>(cc & 0x7f) << (7 * s);
    }
    learnResult_.store(packed, std::memory_order_release);
}

void DubgedriftedProcessor::publishMeter()
{
    const Engine::Meter& m = engine_.meter();
    std::size_t k = 0;
    for (float v : m.lfo)
        meter_[k++].store(v, std::memory_order_relaxed);
    for (float v : m.drift)
        meter_[k++].store(v, std::memory_order_relaxed);
    for (float v : m.random)
        meter_[k++].store(v, std::memory_order_relaxed);
    meter_[k].store(m.envelope, std::memory_order_relaxed);
    for (std::size_t i = 0; i < 4; ++i)
        playedNote_[i].store(m.playedNote[i], std::memory_order_relaxed);
    for (std::size_t i = 0; i < targetMod_.size(); ++i)
        targetMod_[i].store(m.targetMod[i], std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------------------------
// Zustand

void DubgedriftedProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::ValueTree root(kRootType);
    root.setProperty(kVersion, kProcessorStateVersion, nullptr);
    root.appendChild(apvts_.copyState(), nullptr);
    {
        const juce::ScopedLock sl(stateLock_);
        syncLearnedLocked();
        root.appendChild(toTree(state_), nullptr);
    }
    if (auto xml = root.createXml())
        copyXmlToBinary(*xml, destData);
}

void DubgedriftedProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(kRootType.toString()))
        return; // unbrauchbar: alter Zustand bleibt
    const auto root = juce::ValueTree::fromXml(*xml);
    if (!root.isValid())
        return;

    // Zustand: fehlender oder kaputter Knoten -> Standardwerte (fromTree säubert).
    PluginState loaded;
    for (const auto& child : root)
        if (auto s = fromTree(child))
        {
            loaded = std::move(*s);
            break;
        }

    // Parameter: nur bekannte IDs, endliche Werte; fehlende oder unlesbare -> Standardwert. Reihenfolge
    // wie im aktuellen APVTS-Baum, damit erneutes Speichern byte-gleich bleibt.
    const auto storedParams = root.getChildWithName(kParamsType);
    juce::StringArray ids;
    const auto current = apvts_.copyState();
    for (const auto& child : current)
        ids.addIfNotAlreadyThere(child[kParamId].toString());
    for (const auto& id : parameterIds())
        ids.addIfNotAlreadyThere(id);
    juce::ValueTree params(kParamsType);
    for (const auto& id : ids)
    {
        if (apvts_.getParameter(id) == nullptr)
            continue;
        juce::ValueTree p("PARAM");
        p.setProperty(kParamId, id, nullptr);
        const auto stored = storedParams.isValid() ? storedParams.getChildWithProperty(kParamId, id) : juce::ValueTree();
        if (stored.isValid())
            if (const auto v = storedValue(stored[kParamValue]))
                p.setProperty(kParamValue, *v, nullptr);
        params.appendChild(p, nullptr);
    }
    apvts_.replaceState(params);

    if (loaded.randomSeedOnLoad)
        loaded.seed = freshSeed(); // neuer Seed, im Zustand gespeichert

    const juce::ScopedLock sl(stateLock_);
    learnResult_.store(0, std::memory_order_release); // gelernte CCs gehören zum alten Zustand
    state_ = std::move(loaded);
    publishLocked(true);
}

juce::AudioProcessorEditor* DubgedriftedProcessor::createEditor() { return new ui::Editor(*this); }

} // namespace dd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new dd::DubgedriftedProcessor(); }
