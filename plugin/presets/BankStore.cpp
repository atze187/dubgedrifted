#include "plugin/presets/BankStore.h"
#include "plugin/presets/BankArchive.h"
#include <algorithm>

namespace dd {

namespace {

const char* const kBankFile = BankStore::kBankFileName;

juce::String text(const char* utf8) { return juce::String::fromUTF8(utf8); }

BankStore::Result fail(BankStore::Error error, const juce::String& message) { return { error, message }; }

// Schreibt bank.json.tmp neben bank.json und ersetzt bank.json damit.
bool writeAtomically(const juce::File& target, const juce::String& content)
{
    const auto tmp = target.getSiblingFile(target.getFileName() + ".tmp");
    if (!tmp.replaceWithText(content, false, false, "\n"))
    {
        tmp.deleteFile();
        return false;
    }
    if (!tmp.replaceFileIn(target))
    {
        tmp.deleteFile();
        return false;
    }
    return true;
}

// Liest die Bank neu und prüft alle Schutzregeln für eine ändernde Operation.
BankStore::Result readForWrite(const BankStore& store, const juce::String& bank, BankParseResult& parsed)
{
    parsed = store.readBank(bank);
    if (auto r = store.checkBank(bank, parsed); !r.ok())
        return r;
    if (parsed.bank->readOnly)
        return fail(BankStore::Error::ReadOnly, text("The bank is read-only."));
    if (parsed.skipped > 0)
        return fail(BankStore::Error::BankHasUnreadableEntries,
                    text("The bank contains entries this plugin cannot read. "
                         "Changing it would delete them, so nothing is changed."));
    return {};
}

} // namespace

BankStore::Result BankStore::checkParsed(const juce::File& bankFile, const BankParseResult& parsed)
{
    if (!bankFile.existsAsFile())
        return fail(Error::BankMissing, text("The bank does not exist."));
    if (parsed.tooNew)
        return fail(Error::BankTooNew,
                    text("The bank comes from a newer version of Dubgedrifted and is not modified."));
    if (!parsed.bank)
        return fail(Error::BankUnreadable, text("The bank file is corrupt and cannot be read."));
    return {};
}

BankStore::BankStore(juce::File root) : rootDir(std::move(root)) {}

juce::File BankStore::defaultRoot()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Dubgedrifted").getChildFile("Presets");
}

std::vector<Bank> BankStore::factoryBanks(const juce::String& json)
{
    std::vector<Bank> banks;
    if (json.trim().isEmpty())
        return banks;
    if (auto parsed = bankFromJson(json); parsed.bank)
    {
        parsed.bank->readOnly = true;
        banks.push_back(std::move(*parsed.bank));
    }
    return banks;
}

juce::File BankStore::root() const { return rootDir; }

bool BankStore::isUsableBankName(const juce::String& bank) { return bankNameProblem(bank, {}).isEmpty(); }

juce::File BankStore::bankDir(const juce::String& bank) const
{
    return isUsableBankName(bank) ? rootDir.getChildFile(bank) : juce::File();
}

BankStore::Result BankStore::checkBank(const juce::String& bank, const BankParseResult& parsed) const
{
    if (!isUsableBankName(bank))
        return fail(Error::InvalidName, text("The bank name is not valid."));
    return checkParsed(bankDir(bank).getChildFile(kBankFile), parsed);
}

juce::StringArray BankStore::listBanks() const
{
    juce::StringArray banks;
    for (auto& dir : rootDir.findChildFiles(juce::File::findDirectories, false))
        if (isUsableBankName(dir.getFileName()) && dir.getChildFile(kBankFile).existsAsFile())
            banks.add(dir.getFileName());
    banks.sort(true);
    return banks;
}

BankStore::Result BankStore::createBank(const juce::String& name)
{
    if (const auto problem = bankNameProblem(name, {}); problem.isNotEmpty())
        return fail(Error::InvalidName, problem);
    if (listBanks().contains(name, true) || bankDir(name).exists())
        return fail(Error::NameTaken, text("A bank with this name already exists."));

    const auto dir = bankDir(name);
    if (!dir.createDirectory().wasOk() || !writeAtomically(dir.getChildFile(kBankFile), bankToJson({})))
        return fail(Error::WriteFailed, text("The bank could not be created."));
    return {};
}

BankParseResult BankStore::readBank(const juce::String& bank) const
{
    if (!isUsableBankName(bank))
        return {};
    const auto file = bankDir(bank).getChildFile(kBankFile);
    if (!file.existsAsFile())
        return {};
    if (file.getSize() > kMaxBankJsonBytes)
        return { std::nullopt, false, 0 }; // wie beschädigt: nie in den Speicher laden (Message-Thread)
    return bankFromJson(file.loadFileAsString());
}

BankStore::Result BankStore::savePreset(const juce::String& bank, const Preset& preset, bool overwrite)
{
    // Direkt vor dem Ändern neu lesen.
    BankParseResult parsed;
    if (auto r = readForWrite(*this, bank, parsed); !r.ok())
        return r;
    Bank& stored = *parsed.bank;

    if (const auto problem = presetNameProblem(preset.name, Bank {}); problem.isNotEmpty())
        return fail(Error::InvalidName, problem);
    auto clean = sanitizePreset(preset);
    auto existing = std::find_if(stored.presets.begin(), stored.presets.end(),
                                 [&](const Preset& p) { return p.name.equalsIgnoreCase(clean.name); });
    if (existing != stored.presets.end() && !overwrite)
        return fail(Error::NameTaken, presetNameProblem(clean.name, stored));
    if (existing == stored.presets.end() && stored.presets.size() >= static_cast<std::size_t>(kMaxPresetsPerBank))
        return fail(Error::BankFull, text("The bank is full (at most ") + juce::String(kMaxPresetsPerBank)
                                         + " presets).");

    if (existing != stored.presets.end())
        *existing = std::move(clean);
    else
        stored.presets.push_back(std::move(clean));

    if (!writeAtomically(bankDir(bank).getChildFile(kBankFile), bankToJson(stored)))
        return fail(Error::WriteFailed, text("The bank file could not be written."));
    return {};
}

BankStore::Result BankStore::deletePreset(const juce::String& bank, const juce::String& presetName)
{
    BankParseResult parsed;
    if (auto r = readForWrite(*this, bank, parsed); !r.ok())
        return r;
    auto& presets = parsed.bank->presets;
    const auto name = sanitizeName(presetName, kMaxPresetNameLength);
    const auto found = std::find_if(presets.begin(), presets.end(),
                                    [&](const Preset& p) { return p.name.equalsIgnoreCase(name); });
    if (found == presets.end())
        return fail(Error::PresetMissing, text("The preset does not exist in this bank."));
    presets.erase(found);
    if (!writeAtomically(bankDir(bank).getChildFile(kBankFile), bankToJson(*parsed.bank)))
        return fail(Error::WriteFailed, text("The bank file could not be written."));
    return {};
}

BankStore::LoadedPreset BankStore::loadPreset(const juce::String& bank, const juce::String& presetName) const
{
    LoadedPreset loaded;
    const auto parsed = readBank(bank);
    if (loaded.result = checkBank(bank, parsed); !loaded.result.ok())
        return loaded;

    const auto name = sanitizeName(presetName, kMaxPresetNameLength);
    const auto& presets = parsed.bank->presets;
    const auto found = std::find_if(presets.begin(), presets.end(),
                                    [&](const Preset& p) { return p.name.equalsIgnoreCase(name); });
    if (found == presets.end())
    {
        loaded.result = fail(Error::PresetMissing, text("The preset does not exist in this bank."));
        return loaded;
    }
    loaded.preset = *found;
    return loaded;
}

} // namespace dd
