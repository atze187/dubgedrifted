#pragma once
#include <juce_core/juce_core.h>
#include "plugin/presets/BankFormat.h"

namespace ddtest {

// Ein Preset mit krummen Doubles, Metadaten und einem veränderten Zustand.
inline dd::Preset makePreset(const juce::String& name, double cutoff = 137.0 / 700.0)
{
    using namespace dd;
    Preset p;
    p.name = name;
    p.category = Category::DubAtmospheres;
    p.tags = { "dark", "slow" };
    p.author = "Atze";
    p.description = "A test preset";
    p.parameters = parametersWith({}, "dd.filter.cutoff", cutoff);
    p.parameters = parametersWith(p.parameters, "dd.reverb.mix", 0.30000000000000004);
    p.parameters = parametersWith(p.parameters, "dd.delay.sync", true);
    p.parameters = parametersWith(p.parameters, "dd.mod.slot1.amount", 2.0 / 3.0);
    p.nksPages = { { "dd.filter.cutoff", "dd.reverb.mix" }, { "dd.delay.sync" } };
    p.state.seed = 4242;
    p.state.randomSeedOnLoad = true;
    p.state.order = { FxBlock::Delay, FxBlock::Filter, FxBlock::Space, FxBlock::Texture };
    p.state.bypass = { false, true, false, true };
    p.state.slots[9] = { true, Source::Random1, Target::FilterCutoff, 1.0f / 3.0f, Source::None, true };
    p.state.slots[20] = { true, Source::Lfo1, Target::Osc2Level, -0.7f, Source::Drift2, false };
    p.state.groupOn = { true, false, true, false };
    p.state.groupNames = { "Pads", "Lead", "C", "D" };
    p.state.ccAssignments = { 74, 0, 71, 0, 0, 0, 0, 5 };
    return p;
}

// Temporärer Ordner, der am Ende gelöscht wird.
struct TempDir
{
    juce::File dir;
    explicit TempDir(const char* prefix)
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile(prefix, "", false))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
};

} // namespace ddtest
