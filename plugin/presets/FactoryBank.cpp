#include "plugin/presets/FactoryBank.h"
#include <FactoryBankData.h>
#include "plugin/presets/BankStore.h"

namespace dd {

juce::String factoryBankJson()
{
    return juce::String::fromUTF8(FactoryBankData::Factory_bank_json,
                                  static_cast<int>(FactoryBankData::Factory_bank_jsonSize));
}

std::vector<Bank> loadFactoryBanks() { return BankStore::factoryBanks(factoryBankJson()); }

} // namespace dd
