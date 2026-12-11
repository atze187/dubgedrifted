#pragma once
#include <optional>
#include <juce_core/juce_core.h>
#include "engine/ModIds.h"

namespace dd {

// Link between modulation targets (engine/ModIds.h) and host parameters (ParameterLayout.cpp): the
// parameter a matrix target modulates. All 73 targets have one; the value the engine reports in
// Engine::Meter::targetMod for a target is in the unit of that parameter.
//
// The oscillator, LFO and drift ids are derived from the target index; the effect blocks use one small
// table in the order of enum Target. tests/plugin/test_TargetParams.cpp checks that every id exists, that
// the mapping is one-to-one, and that the engine meter of an unmodulated target equals the parameter.
juce::String targetParamId(Target t); // empty for an invalid target

// Inverse: the target modulating a parameter, or nullopt (waves, modes, toggles, envelope, ...).
std::optional<Target> paramIdTarget(const juce::String& paramId);

} // namespace dd
