#pragma once
#include <array>
#include <cstdint>

namespace dd {

enum class OscMode { Auto, Midi, Both };

class VoiceAllocator
{
public:
    struct NoteOnResult
    {
        int osc = -1;
        int stolenNote = -1; // -1 if nothing was stolen
    };

    void setModes(const std::array<OscMode, 4>& modes);
    NoteOnResult noteOn(int note);
    int noteOff(int note); // oscillator index or -1
    void allNotesOff();
    int noteFor(int osc) const { return note_[static_cast<std::size_t>(osc)]; }
    bool anyHeld() const;
    int lastNote() const { return lastNote_; }

private:
    std::array<OscMode, 4> modes_{OscMode::Auto, OscMode::Auto, OscMode::Auto, OscMode::Auto};
    std::array<int, 4> note_{-1, -1, -1, -1};
    std::array<std::uint64_t, 4> age_{0, 0, 0, 0};
    std::uint64_t counter_ = 0;
    int lastNote_ = -1;
};

} // namespace dd
