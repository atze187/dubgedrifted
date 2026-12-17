#include "plugin/DubgedriftedProcessor.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include "plugin/presets/BankStore.h"
#include "plugin/presets/PresetValues.h"
#include "plugin/ui/Editor.h"

namespace dd {

// processBlock kopiert die Parameter pro Block (heldParams_): das muss eine reine Speicherkopie sein.
static_assert(std::is_trivially_copyable_v<EngineParams>, "EngineParams must stay allocation-free to copy");

namespace {

const juce::Identifier kRootType{"Dubgedrifted"};
const juce::Identifier kParamsType{"Parameters"};
const juce::Identifier kVersion{"version"};
const juce::Identifier kParamId{"id"};
const juce::Identifier kParamValue{"value"};
// Aktives Preset im Host-Zustand (Eigenschaften der Wurzel, nur wenn eins aktiv ist).
const juce::Identifier kPresetBank{"presetBank"};
const juce::Identifier kPresetName{"presetName"};
const juce::Identifier kPresetRef{"presetRef"};

juce::String hashText(const juce::String& fingerprint) { return juce::String::toHexString(fingerprint.hashCode64()); }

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
#ifdef DD_TEST_HOOKS
    presetRoot_ = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dd-test-presets");
#else
    presetRoot_ = BankStore::defaultRoot();
#endif
    {
        const juce::ScopedLock sl(stateLock_);
        publishLocked(false);
    }
    if (trace::enabled())
    {
#ifdef JucePlugin_VersionString
        trace::logHeader(JucePlugin_VersionString);
#else
        trace::logHeader("(test build)");
#endif
        paramTrace_ = std::make_unique<trace::ParamTrace>(*this);
        trace::log("processor created");
    }
}

// ---------------------------------------------------------------------------------------------
// Übergabe Message -> Audio

void DubgedriftedProcessor::publishLocked(bool reseed)
{
    ++generation_;
    Published& w = handoff_.writeBuffer();
    w.state = state_;
    w.generation = generation_;
    w.presetSerial = presetSerial_;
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

// ---------------------------------------------------------------------------------------------
// Presets (Message-Thread)

void DubgedriftedProcessor::loadPreset(const Preset& preset, const juce::String& bank)
{
    if (trace::enabled())
        trace::log("loadPreset start bank=\"" + bank + "\" name=\"" + preset.name + "\"");
    PluginState next = sanitize(preset.state);
    if (next.randomSeedOnLoad)
        next.seed = freshSeed(); // nicht deterministisch, steht danach im Zustand (und wird so gespeichert)
    finishPresetSwitch(preset, std::move(next), bank, beginPresetSwitch());
    if (trace::enabled())
        trace::log("loadPreset finished");
}

std::uint32_t DubgedriftedProcessor::beginPresetSwitch()
{
    // Gegenstueck zum acquire-Fence des Prozessors (buildParams): Der Zaehler wird seq_cst erhoeht und
    // JUCEs AudioParameterFloat/Bool/Choice::setValue schreibt seine std::atomic<float> ebenfalls
    // seq_cst (= release). Wer im Audio-Thread einen neuen Parameterwert sieht (relaxed Load, dann
    // acquire-Fence), sieht deshalb auch den neuen Zaehler. Auf ARM/macOS haengt die Korrektheit an
    // dieser Paarung; ein weiterer Fence auf der Schreibseite ist nicht noetig.
    // Zuerst anfordern: ab hier friert der Audio-Thread seine Parameter ein und blendet mit dem alten
    // Klang aus; die Parameter- und Zustandswerte danach übernimmt er erst am Nullpunkt der Blende,
    // und erst wenn der Zustand mit diesem Zähler angekommen ist (presetSerial in Published).
    const auto serial = presetRequest_.fetch_add(1u, std::memory_order_seq_cst) + 1u;
    if (trace::enabled())
        trace::log("beginPresetSwitch serial=" + juce::String(serial));
    return serial;
}

void DubgedriftedProcessor::finishPresetSwitch(const Preset& preset, PluginState next, const juce::String& bank,
                                               std::uint32_t serial)
{
    if (trace::enabled())
        trace::log("finishPresetSwitch serial=" + juce::String(serial) + " (applying values)");
    cancelLearn(); // vor dem Publish: wer den neuen Zustand sieht, sieht auch den Abbruch
    applyPresetValues(apvts_, preset);
    {
        const juce::ScopedLock sl(stateLock_);
        learnResult_.store(0, std::memory_order_release); // gelernte CCs gehören zum alten Zustand
        state_ = std::move(next);
        presetSerial_ = serial;
        publishLocked(false); // kein pendingReseed_: der Audio-Thread startet die Engine am Nullpunkt neu
    }
    const auto ref = hashText(currentFingerprint());
    const juce::ScopedLock sl(stateLock_);
    active_ = {bank, sanitizeName(preset.name, kMaxPresetNameLength)};
    activeRef_ = ref;
}

DubgedriftedProcessor::ActivePreset DubgedriftedProcessor::activePreset() const
{
    const juce::ScopedLock sl(stateLock_);
    return active_;
}

Preset DubgedriftedProcessor::captureCurrent(const juce::String& name, Category category, const juce::StringArray& tags,
                                             const juce::String& author, const juce::String& description)
{
    return capturePreset(apvts_, getPluginState(), name, category, tags, author, description);
}

juce::String DubgedriftedProcessor::currentFingerprint() { return presetFingerprint(captureCurrent()); }

juce::String DubgedriftedProcessor::referenceFingerprintHash()
{
    {
        const juce::ScopedLock sl(stateLock_);
        if (activeRef_.isNotEmpty())
            return activeRef_;
    }
    // Ohne aktives Preset: der Klang eines frischen Prozessors (Standardwerte, PluginState{}).
    Preset fresh;
    auto* params = new juce::DynamicObject();
    fresh.parameters = juce::var(params);
    for (const auto& id : parameterIds())
        if (auto* p = apvts_.getParameter(id))
        {
            if (dynamic_cast<juce::AudioParameterBool*>(p) != nullptr)
                params->setProperty(juce::Identifier(id), p->getDefaultValue() >= 0.5f);
            else
                params->setProperty(juce::Identifier(id), static_cast<double>(p->convertFrom0to1(p->getDefaultValue())));
        }
    for (int i = 0; i < kNumAutomatableSlots; ++i)
        if (auto* p = apvts_.getParameter(slotAmountId(i)))
            fresh.state.slots[static_cast<std::size_t>(i)].amount = p->convertFrom0to1(p->getDefaultValue());
    return hashText(presetFingerprint(sanitizePreset(std::move(fresh))));
}

bool DubgedriftedProcessor::hasUnsavedChanges() { return hashText(currentFingerprint()) != referenceFingerprintHash(); }

void DubgedriftedProcessor::setActivePreset(const juce::String& bank, const juce::String& name)
{
    const auto clean = sanitizeName(name, kMaxPresetNameLength);
    const auto ref = clean.isEmpty() ? juce::String() : hashText(currentFingerprint());
    const juce::ScopedLock sl(stateLock_);
    active_ = clean.isEmpty() ? ActivePreset{} : ActivePreset{bank, clean};
    activeRef_ = ref;
}

void DubgedriftedProcessor::requestLearn(int slot)
{
    if (slot < 0 || slot >= kNumCcAssignments)
        return;
    learning_.store(slot, std::memory_order_release);
    learnRequest_.store(slot, std::memory_order_release);
}

void DubgedriftedProcessor::cancelLearn()
{
    learnRequest_.store(kLearnCancel, std::memory_order_release);
    learning_.store(-1, std::memory_order_release);
}

void DubgedriftedProcessor::clearCcAssignment(int slot)
{
    if (slot < 0 || slot >= kNumCcAssignments)
        return;
    if (learningSlot() == slot)
        cancelLearn();
    const juce::ScopedLock sl(stateLock_);
    syncLearnedLocked();
    state_.ccAssignments[static_cast<std::size_t>(slot)] = 0;
    publishLocked(false);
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
    if (trace::enabled())
        trace::log("prepareToPlay sr=" + juce::String(sampleRate) + " block=" + juce::String(samplesPerBlock));
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate > 0.0) ? sampleRate : 48000.0;
    pendingReseed_.exchange(false, std::memory_order_acq_rel); // prepare startet ohnehin mit dem Seed
    fadeLen_ = std::max(1, static_cast<int>(std::lround(kPresetFadeSeconds * sampleRate_)));
    fadePos_ = fadeLen_;
    fade_ = Fade::None;
    presetSeen_ = presetRequest_.load(std::memory_order_seq_cst);
    consumeState();
    // Ein fertig übergebener Preset-Wechsel gilt sofort (prepare startet die Engine mit dem neuen
    // Zustand neu). Ist der Zustand der zuletzt angeforderten Ladung noch nicht da (loadPreset läuft auf
    // einem anderen Thread gerade), bleibt der Wechsel offen: Stille (Hold), bis er ankommt, dann
    // Neustart und Einblenden wie sonst.
    if (handoff_.readBuffer().presetSerial != presetSeen_)
    {
        fadePos_ = 0;
        fade_ = Fade::Hold;
    }
    buildParams();
    // setParams vor prepare: die Engine übernimmt Seed, CC-Zuweisungen, Bypass und Reihenfolge
    // ohne Überblendung (Engine::prepare setzt die CC-Zuweisungen zurück und wendet sie neu an).
    engine_.setParams(params_);
    engine_.prepare(sampleRate_, std::max(1, samplesPerBlock));
    if (learnSlot_ >= 0) // prepare beendet das Learn der Engine; eine noch offene Anfrage bleibt
    {
        int armed = learnSlot_;
        if (learnRequest_.load(std::memory_order_acquire) == kLearnNone)
            learning_.compare_exchange_strong(armed, -1, std::memory_order_acq_rel);
    }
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

    // Preset-Wechsel: solange ausgeblendet wird (Out/Hold), bleiben die Parameter eingefroren (der alte
    // Klang blendet aus); neue Parameter und Zustand kommen erst am Nullpunkt (renderFaded).
    // loadPreset zählt presetRequest_ hoch, bevor es die Parameter setzt: wer nach buildParams einen
    // neuen Zähler sieht, hat vielleicht schon neue Werte gelesen und nimmt die alten zurück.
    const bool live = fade_ == Fade::None || fade_ == Fade::In;
    if (live)
    {
        heldParams_ = params_; // Kopie ohne Allokation (nur Arrays und Zahlen)
        buildParams();
    }
    // Die APVTS-Werte liest buildParams relaxed; der Zaun ordnet sie vor das Lesen des Zählers (sonst
    // dürfte z.B. ARM/Apple Silicon den Zähler früher lesen als die Werte und einen halb geschriebenen
    // Parametersatz übersehen). Gegenstück: der seq_cst-fetch_add in beginPresetSwitch.
    std::atomic_thread_fence(std::memory_order_acquire);
    const std::uint32_t request = presetRequest_.load(std::memory_order_seq_cst);
    if (request != presetSeen_)
    {
        presetSeen_ = request;
        if (live)
        {
            params_ = heldParams_;
            fade_ = Fade::Out; // aus None: fadePos_ == fadeLen_; aus In: von der aktuellen Verstärkung aus
        }
    }
    else if (reseed && fade_ == Fade::In)
    {
        // Host-Zustand mitten in der Einblendung: kein harter Neustart, sondern wie ein Preset-Wechsel
        // von der aktuellen Verstärkung aus ausblenden; der Nullpunkt startet mit dem neuesten Zustand neu.
        params_ = heldParams_;
        fade_ = Fade::Out;
    }
    if (fade_ == Fade::None || fade_ == Fade::In)
    {
        // Jeder Block: setParams ist billig (Kopie der Parameter, Änderungserkennung in der Engine).
        engine_.setParams(params_);
        if (reseed)
            engine_.reseed(handoff_.readBuffer().state.seed); // geladener Zustand: Neustart ohne Allokation
    }
    // In Out/Hold (auch aus In, siehe oben) entfällt ein reseed von setStateInformation: der Nullpunkt
    // startet die Engine ohnehin mit dem dann neuesten Zustand neu. Ohne Blende (None) bleibt es beim
    // harten Neustart (bit-gleich zum Offline-Render, siehe Determinismus-Tests).

    const int learn = learnRequest_.exchange(kLearnNone, std::memory_order_acq_rel);
    if (learn == kLearnCancel)
    {
        engine_.cancelCcLearn();
        learnSlot_ = -1;
    }
    else if (learn >= 0 && learn < kNumCcAssignments)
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
            renderFaded(buffer, pos, at - pos, host);
            pos = at;
        }
        handleMidi(meta.data, meta.numBytes);
    }
    if (pos < n)
        renderFaded(buffer, pos, n - pos, host);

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

// Preset-Blende. Out: alter Klang, Verstärkung fällt je Sample um 1/fadeLen_ bis 0 (Nullpunkt nach
// fadePos_ Samples). Hold: Stille, bis der Zustand des zuletzt angeforderten Presets angekommen ist;
// dann neue Parameter, Engine::reseed (Neustart; die O(Puffer)-Arbeit von reseed fällt so in die
// schon stille Stelle, siehe Header) und In: Verstärkung steigt je Sample um 1/fadeLen_ bis 1.
// Ohne Blende (None) unverändert renderRange: bit-gleich zu vorher.
void DubgedriftedProcessor::renderFaded(juce::AudioBuffer<float>& buffer, int start, int length, const HostPosition& host)
{
    while (length > 0)
    {
        switch (fade_)
        {
        case Fade::None:
            renderRange(buffer, start, length, host);
            return;
        case Fade::Out:
        {
            const int m = std::min(length, fadePos_);
            if (m > 0)
            {
                renderRange(buffer, start, m, host);
                applyFadeRamp(buffer, start, m, -1);
                start += m;
                length -= m;
            }
            if (fadePos_ == 0)
                fade_ = Fade::Hold;
            break;
        }
        case Fade::Hold:
            if (!switchStateArrived())
            {
                for (int ch = 0; ch < std::min(2, buffer.getNumChannels()); ++ch)
                    buffer.clear(ch, start, length);
                return; // die Engine steht still, bis der Zustand da ist (sie startet danach ohnehin neu)
            }
            buildParams();
            engine_.setParams(params_);
            engine_.reseed(handoff_.readBuffer().state.seed);
            fadePos_ = 0;
            fade_ = Fade::In;
            break;
        case Fade::In:
        {
            const int m = std::min(length, fadeLen_ - fadePos_);
            renderRange(buffer, start, m, host);
            applyFadeRamp(buffer, start, m, +1);
            start += m;
            length -= m;
            if (fadePos_ >= fadeLen_)
            {
                fadePos_ = fadeLen_;
                fade_ = Fade::None;
            }
            break;
        }
        }
    }
}

void DubgedriftedProcessor::applyFadeRamp(juce::AudioBuffer<float>& buffer, int start, int length, int direction)
{
    const int channels = std::min(2, buffer.getNumChannels());
    const float inv = 1.0f / static_cast<float>(fadeLen_);
    float* l = channels >= 1 ? buffer.getWritePointer(0, start) : nullptr;
    float* r = channels >= 2 ? buffer.getWritePointer(1, start) : nullptr;
    for (int i = 0; i < length; ++i)
    {
        fadePos_ += direction;
        const float g = static_cast<float>(fadePos_) * inv;
        if (l != nullptr)
            l[i] *= g;
        if (r != nullptr)
            r[i] *= g;
    }
}

bool DubgedriftedProcessor::switchStateArrived()
{
    // loadPreset kann mitten im Block fertig geworden sein (beides wait-free); eine noch neuere Anfrage
    // gewinnt (die Parameter sind im Hold ohnehin eingefroren).
    presetSeen_ = presetRequest_.load(std::memory_order_seq_cst);
    consumeState();
    return handoff_.readBuffer().presetSerial == presetSeen_;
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
    int finished = learnSlot_;
    learnSlot_ = -1;
    std::uint64_t packed = (1ull << 63) | (static_cast<std::uint64_t>(audioGeneration_ & 0x7fu) << 56);
    for (int s = 0; s < kNumCcAssignments; ++s)
    {
        const int cc = engine_.ccAssignment(s);
        ccAudio_[static_cast<std::size_t>(s)] = cc;
        packed |= static_cast<std::uint64_t>(cc & 0x7f) << (7 * s);
    }
    // Sofort in die Engine-Parameter: sonst sähe setParams ein Löschen, das vor dem nächsten Block
    // veröffentlicht wird, nicht als Änderung (0 -> 0) und die Engine behielte den gelernten CC.
    params_.ccAssign = ccAudio_;
    engine_.setParams(params_);
    learnResult_.store(packed, std::memory_order_release);
    // Nach dem Ergebnis: wer "kein Learn" liest, bekommt von getPluginState schon den neuen CC.
    if (learnRequest_.load(std::memory_order_acquire) == kLearnNone)
        learning_.compare_exchange_strong(finished, -1, std::memory_order_acq_rel);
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
        if (active_.name.isNotEmpty())
        {
            root.setProperty(kPresetBank, active_.bank, nullptr);
            root.setProperty(kPresetName, active_.name, nullptr);
            root.setProperty(kPresetRef, activeRef_, nullptr);
        }
    }
    if (auto xml = root.createXml())
        copyXmlToBinary(*xml, destData);
}

void DubgedriftedProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (trace::enabled())
        trace::log("setStateInformation bytes=" + juce::String(sizeInBytes));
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

    // Aktives Preset: Namen gesäubert (die Bank wird nur angezeigt und beim Speichern über die
    // Bankliste aufgelöst), Referenz nur als Hex-Text.
    ActivePreset active{sanitizeName(root[kPresetBank].toString(), kMaxBankNameLength),
                        sanitizeName(root[kPresetName].toString(), kMaxPresetNameLength)};
    juce::String ref = root[kPresetRef].toString().substring(0, 32);
    if (active.name.isEmpty() || ref.isEmpty() || !ref.containsOnly("0123456789abcdef"))
    {
        active = {};
        ref = {};
    }

    // Der Seed bleibt, wie er gespeichert ist, auch im Modus "Zufalls-Seed beim Laden": der wird nur beim
    // Laden eines Presets (loadPreset) gezogen, nicht wenn der Host die Sitzung wiederherstellt (Projekt
    // oeffnen, Spur duplizieren, Undo). So klingt ein gespeichertes Projekt mit demselben Seed (R20).

    cancelLearn(); // vor dem Publish: wer den neuen Zustand sieht, sieht auch den Abbruch
    {
        const juce::ScopedLock sl(stateLock_);
        learnResult_.store(0, std::memory_order_release); // gelernte CCs gehören zum alten Zustand
        state_ = std::move(loaded);
        active_ = active;
        activeRef_ = ref;
        publishLocked(true);
    }
}

juce::AudioProcessorEditor* DubgedriftedProcessor::createEditor()
{
    trace::log("createEditor");
    return new ui::Editor(*this);
}

} // namespace dd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new dd::DubgedriftedProcessor(); }
