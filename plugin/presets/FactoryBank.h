#pragma once
#include <vector>
#include <juce_core/juce_core.h>
#include "plugin/presets/BankFormat.h"

namespace dd {

// Text der eingebetteten Werksbank (plugin/presets/factory/Factory.bank.json). Die Datei wird mit
// tools/make_factory_bank erzeugt, nicht von Hand bearbeitet.
juce::String factoryBankJson();

// BankStore::factoryBanks(factoryBankJson()): genau eine schreibgeschützte Bank, bei beschädigtem
// Text eine leere Liste. Der Name der Bank ist BankStore::kFactoryBankName.
std::vector<Bank> loadFactoryBanks();

} // namespace dd
