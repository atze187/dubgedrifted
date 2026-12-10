#include "engine/VoiceAllocator.h"

namespace dd {

void VoiceAllocator::setModes(const std::array<OscMode, 4>& modes)
{
    modes_ = modes;
    for (std::size_t i = 0; i < 4; ++i)
        if (modes_[i] == OscMode::Auto)
            note_[i] = -1;
}

VoiceAllocator::NoteOnResult VoiceAllocator::noteOn(int note)
{
    NoteOnResult res;
    lastNote_ = note;

    int target = -1;
    for (std::size_t i = 0; i < 4; ++i)
        if (note_[i] == note)
        {
            target = static_cast<int>(i); // same note again: retrigger, no second oscillator
            break;
        }

    if (target < 0)
        for (std::size_t i = 0; i < 4; ++i)
            if (modes_[i] != OscMode::Auto && note_[i] < 0)
            {
                target = static_cast<int>(i);
                break;
            }

    if (target < 0)
    {
        std::uint64_t oldest = ~std::uint64_t{0};
        for (std::size_t i = 0; i < 4; ++i)
            if (modes_[i] != OscMode::Auto && age_[i] < oldest)
            {
                oldest = age_[i];
                target = static_cast<int>(i);
            }
        if (target < 0)
            return res; // no MIDI-capable oscillator
        res.stolenNote = note_[static_cast<std::size_t>(target)];
    }

    note_[static_cast<std::size_t>(target)] = note;
    age_[static_cast<std::size_t>(target)] = ++counter_;
    res.osc = target;
    return res;
}

int VoiceAllocator::noteOff(int note)
{
    for (std::size_t i = 0; i < 4; ++i)
        if (note_[i] == note)
        {
            note_[i] = -1;
            return static_cast<int>(i);
        }
    return -1;
}

void VoiceAllocator::allNotesOff() { note_.fill(-1); }

bool VoiceAllocator::anyHeld() const
{
    for (int n : note_)
        if (n >= 0)
            return true;
    return false;
}

} // namespace dd
