#include "engine/MidiSources.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
constexpr double kTimeConstantSeconds = 0.0025;

bool finite(float v) { return std::isfinite(v); }
double clamp01(float v) { return static_cast<double>(std::clamp(v, 0.0f, 1.0f)); }
} // namespace

void MidiSources::prepare(double sampleRate)
{
    const double sr = (std::isfinite(sampleRate) && sampleRate > 0.0) ? sampleRate : 48000.0;
    decayPerSample_ = std::exp(-1.0 / (kTimeConstantSeconds * sr));
    slotCc_.fill(0);
    slotValue_.fill(Smoothed{});
    learnSlot_ = -1;
    modWheel_ = aftertouch_ = pitchBend_ = Smoothed{};
    note_ = velocity_ = releaseVelocity_ = 0.0f;
}

void MidiSources::assign(int slot, int cc)
{
    // Der CC wandert: ein anderer Slot mit demselben CC wird frei.
    for (int i = 0; i < kNumCcSlots; ++i)
        if (i != slot && slotCc_[static_cast<std::size_t>(i)] == cc)
        {
            slotCc_[static_cast<std::size_t>(i)] = 0;
            slotValue_[static_cast<std::size_t>(i)].target = 0.0;
        }
    slotCc_[static_cast<std::size_t>(slot)] = cc;
}

void MidiSources::setCcAssignment(int slot, int cc)
{
    if (slot < 0 || slot >= kNumCcSlots || cc < 0 || cc > 127 || cc == 1)
        return;
    if (learnSlot_ == slot)
        learnSlot_ = -1;
    if (cc == 0)
    {
        slotCc_[static_cast<std::size_t>(slot)] = 0;
        slotValue_[static_cast<std::size_t>(slot)].target = 0.0;
        return;
    }
    assign(slot, cc);
}

int MidiSources::ccAssignment(int slot) const
{
    return (slot >= 0 && slot < kNumCcSlots) ? slotCc_[static_cast<std::size_t>(slot)] : 0;
}

void MidiSources::startLearn(int slot)
{
    if (slot >= 0 && slot < kNumCcSlots)
        learnSlot_ = slot;
}

bool MidiSources::isLearning(int slot) const { return slot >= 0 && slot == learnSlot_; }

void MidiSources::onCc(int cc, float value01)
{
    if (cc < 0 || cc > 127 || !finite(value01))
        return;
    const double v = clamp01(value01);
    if (cc == 1)
    {
        modWheel_.target = v;
        return;
    }
    if (cc == 0)
        return;
    if (learnSlot_ >= 0)
    {
        assign(learnSlot_, cc);
        learnSlot_ = -1;
    }
    for (int i = 0; i < kNumCcSlots; ++i)
        if (slotCc_[static_cast<std::size_t>(i)] == cc)
            slotValue_[static_cast<std::size_t>(i)].target = v;
}

void MidiSources::onNoteOn(int note, float velocity01)
{
    if (note < 0 || note > 127 || !finite(velocity01))
        return;
    note_ = static_cast<float>(note) / 127.0f;
    velocity_ = static_cast<float>(clamp01(velocity01));
}

void MidiSources::onNoteOff(int note, float releaseVelocity01)
{
    if (note < 0 || note > 127 || !finite(releaseVelocity01))
        return;
    releaseVelocity_ = static_cast<float>(clamp01(releaseVelocity01));
}

void MidiSources::onPitchBend(float v)
{
    if (finite(v))
        pitchBend_.target = static_cast<double>(std::clamp(v, -1.0f, 1.0f));
}

void MidiSources::onAftertouch(float v)
{
    if (finite(v))
        aftertouch_.target = clamp01(v);
}

void MidiSources::process(int numSamples)
{
    if (numSamples <= 0)
        return;
    // n Schritte von s += (t - s) * (1 - d) ergeben exakt s = t + (s - t) * d^n.
    const double dn = std::pow(decayPerSample_, static_cast<double>(numSamples));
    auto step = [dn](Smoothed& s) { s.state = s.target + (s.state - s.target) * dn; };
    step(modWheel_);
    step(aftertouch_);
    step(pitchBend_);
    for (auto& s : slotValue_)
        step(s);
}

void MidiSources::fill(SourceValues& values) const
{
    auto set = [&values](Source s, float v) { values[static_cast<std::size_t>(s)] = v; };
    set(Source::Note, note_);
    set(Source::Velocity, velocity_);
    set(Source::ReleaseVelocity, releaseVelocity_);
    set(Source::Aftertouch, static_cast<float>(aftertouch_.state));
    set(Source::ModWheel, static_cast<float>(modWheel_.state));
    set(Source::PitchBend, static_cast<float>(pitchBend_.state));
    for (int i = 0; i < kNumCcSlots; ++i)
        values[static_cast<std::size_t>(static_cast<int>(Source::Cc1) + i)] =
            static_cast<float>(slotValue_[static_cast<std::size_t>(i)].state);
}

} // namespace dd
