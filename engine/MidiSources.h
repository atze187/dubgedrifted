#pragma once
#include <array>
#include "engine/ModMatrix.h"

namespace dd {

// MIDI-Modulationsquellen (spec 2 "Globale MIDI-Werte", 4.1 MIDI): Note, Velocity, Release
// Velocity, Aftertouch, Mod Wheel (CC 1), Pitch Bend und 8 frei zuweisbare CC-Slots mit Learn.
// Aftertouch, Mod Wheel, Pitch Bend und CC-Slots werden mit einem Einpol-Filter geglaettet
// (Zeitkonstante 2,5 ms, nach 10 ms ueber 98 %); Note, Velocity und Release Velocity sind sofort.
// Echtzeitfest: keine Allokation, keine Locks.
class MidiSources
{
public:
    static constexpr int kNumCcSlots = 8;

    void prepare(double sampleRate);
    // slot 0..7, cc 1..127 (0 = frei). CC 1 (Mod Wheel) ist nicht zuweisbar und wird ignoriert.
    // Ein bereits an anderer Stelle benutzter CC wandert in diesen Slot.
    void setCcAssignment(int slot, int cc);
    int ccAssignment(int slot) const; // 0 = frei, ungueltiger Slot -> 0
    void startLearn(int slot);
    void cancelLearn() { learnSlot_ = -1; }
    bool isLearning(int slot) const;
    void onCc(int cc, float value01);
    void onNoteOn(int note, float velocity01);
    void onNoteOff(int note, float releaseVelocity01);
    void onPitchBend(float v);  // -1..+1
    void onAftertouch(float v); // 0..1
    // Rueckt die Glaettung um numSamples vor (exakte geschlossene Form, blockgroessenunabhaengig).
    void process(int numSamples);
    // Schreibt nur die MIDI-Quellen, alle anderen Eintraege bleiben unveraendert.
    void fill(SourceValues& values) const;

private:
    struct Smoothed
    {
        double target = 0.0;
        double state = 0.0;
    };
    void assign(int slot, int cc);

    double decayPerSample_ = 0.0;
    std::array<int, kNumCcSlots> slotCc_{};
    std::array<Smoothed, kNumCcSlots> slotValue_{};
    int learnSlot_ = -1;
    Smoothed modWheel_, aftertouch_, pitchBend_;
    float note_ = 0.0f, velocity_ = 0.0f, releaseVelocity_ = 0.0f;
};

} // namespace dd
