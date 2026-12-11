// dd_make_factory_bank: schreibt die Werksbank (plugin/presets/factory/Factory.bank.json) aus der
// Definition in FactoryPresets.cpp.
//
//   dd_make_factory_bank <Ausgabedatei>            Bank erzeugen und schreiben
//   dd_make_factory_bank --report                  Pegel jedes Presets (10 s, ohne MIDI) auf stdout
//
// Neu erzeugen (aus dem Repository-Wurzelverzeichnis):
//   cmake -S . -B build -DDD_BUILD_TOOLS=ON
//   cmake --build build --config Release --target dd_make_factory_bank
//   build/tools/make_factory_bank/dd_make_factory_bank_artefacts/Release/dd_make_factory_bank.exe plugin/presets/factory/Factory.bank.json
// Danach das Plugin und die Tests neu bauen (die Datei wird als Ressource eingebettet).
#include <cstdio>
#include <string>
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/presets/BankFormat.h"
#include "tools/make_factory_bank/FactoryPresets.h"

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const std::string arg = argc > 1 ? argv[1] : "";
    if (arg.empty())
    {
        std::fprintf(stderr, "usage: dd_make_factory_bank <output.json> | --report\n");
        return 2;
    }

    try
    {
        const auto bank = dd::factory::buildFactoryBank();
        if (arg == "--report")
        {
            std::printf("%-18s %8s %8s %8s | note: %8s %8s\n", "preset", "rms dB", "peak dB", ">-1dB", "rms dB", "peak dB");
            for (const auto& p : bank.presets)
            {
                const auto a = dd::factory::analyse(dd::factory::renderPreset(p, 10.0));
                const auto n = dd::factory::analyse(dd::factory::renderPreset(p, 4.0, true));
                std::printf("%-18s %8.2f %8.2f %7.2f%% | %17.2f %8.2f\n", p.name.toRawUTF8(), a.rmsDb, a.peakDb,
                            a.fractionAboveMinus1 * 100.0, n.rmsDb, n.peakDb);
            }
            return 0;
        }

        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(arg.c_str()));
        if (!out.getParentDirectory().createDirectory().wasOk()
            || !out.replaceWithText(dd::bankToJson(bank), false, false, "\n"))
        {
            std::fprintf(stderr, "could not write %s\n", out.getFullPathName().toRawUTF8());
            return 1;
        }
        std::printf("wrote %d presets to %s\n", static_cast<int>(bank.presets.size()), out.getFullPathName().toRawUTF8());
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
