#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "engine/Lfo.h"

namespace dd {

// Host-Position am Blockanfang.
struct HostPosition
{
    HostTime time{}; // valid nur, wenn Tempo, PPQ-Position und Sekunden gemeldet und endlich sind
    bool playing = false;
};

// Liest die Position des Playheads. Ein fehlender Playhead (nullptr), eine fehlende Position oder
// ein fehlender bzw. nicht endlicher Wert (Tempo <= 0, PPQ, Sekunden) ergibt time.valid = false.
HostPosition readHostPosition(juce::AudioPlayHead* playHead);
HostPosition toHostPosition(const juce::Optional<juce::AudioPlayHead::PositionInfo>& position);

// Host-Zeit am Sample offset des Blocks: bei laufendem Transport seconds + offset/sr und
// ppq + offset * bpm / 60 / sr. Bei stehendem Transport (oder ungültiger Zeit) unverändert, damit die
// Engine einen stehenden Transport weiterhin an gleichen Blockanfängen erkennt.
HostTime hostTimeAt(const HostPosition& block, int offset, double sampleRate);

} // namespace dd
