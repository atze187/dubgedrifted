#include "plugin/presets/BankArchive.h"
#include <algorithm>
#include <memory>
#include <vector>

namespace dd {

namespace {

const char* const kBankFile = BankStore::kBankFileName;
const char* const kMacMetadataDir = "__MACOSX"; // Resource Forks, die der macOS-Archivierer anlegt
constexpr int kCompressionLevel = 9;
constexpr int kCopyChunk = 65536;
constexpr int kMaxNameCounter = 9999;

juce::String text(const char* utf8) { return juce::String::fromUTF8(utf8); }

BankStore::Result fail(BankStore::Error error, const juce::String& message) { return { error, message }; }
BankStore::Result invalid(const juce::String& message) { return fail(BankStore::Error::ArchiveInvalid, message); }
BankStore::Result unpackFailed()
{
    return fail(BankStore::Error::WriteFailed, text("The bank could not be extracted into the preset folder."));
}

struct ArchivePlan
{
    juce::String top;      // der eine oberste Ordner
    int bankJsonIndex = -1; // Zip-Eintrag von <top>/bank.json
    juce::int64 bankJsonSize = 0;
};

// Prüft jeden Eintrag des Zips, ohne etwas zu schreiben, und füllt plan.
BankStore::Result planImport(const juce::ZipFile& zip, const ArchiveLimits& limits, ArchivePlan& plan)
{
    const int count = zip.getNumEntries();
    if (count == 0)
        return invalid(text("The zip file is empty or cannot be read."));
    if (count > limits.maxEntries)
        return fail(BankStore::Error::ArchiveTooLarge,
                    text("The zip file has too many entries (at most ") + juce::String(limits.maxEntries) + ").");

    const auto oneFolder = text("The zip file must contain exactly one bank folder.");
    juce::int64 total = 0; // höchstens 65535 Einträge zu je höchstens 4 GiB: kein Überlauf
    juce::StringArray seen;
    for (int i = 0; i < count; ++i)
    {
        const auto& entry = *zip.getEntry(i);
        const auto& name = entry.filename;
        total += entry.uncompressedSize;

        const bool isFolder = name.endsWithChar('/');
        const auto path = isFolder ? name.dropLastCharacters(1) : name;
        juce::StringArray parts;
        parts.addTokens(path, "/", "");
        const bool safe = !entry.isSymbolicLink && path.isNotEmpty() && !path.startsWithChar('/') && !path.contains("//")
                          && std::all_of(parts.begin(), parts.end(), [](const juce::String& p) { return isPortableFileName(p); });
        if (!safe)
            return invalid(text("The zip file contains an invalid path: ") + name);

        // macOS-Metadaten werden übersprungen, nie entpackt (die Pfade sind oben trotzdem geprüft).
        if (parts[0] == kMacMetadataDir || (!isFolder && parts.size() > 1 && parts[parts.size() - 1].startsWith("._")))
            continue;
        if (parts.size() == 1 && !isFolder)
            return invalid(oneFolder);
        if (plan.top.isEmpty())
            plan.top = parts[0];
        else if (parts[0] != plan.top)
            return invalid(oneFolder);

        parts.remove(0);
        if (isFolder && parts.isEmpty())
            continue;
        if (!isFolder && parts.size() == 1 && parts[0] != kBankFile)
            continue; // andere Dateien neben bank.json (.DS_Store, Thumbs.db, desktop.ini, ...) bleiben im Zip
        if (isFolder || parts.size() != 1)
            return invalid(text("The zip file contains a foreign folder or file: ") + name);

        // <top>/bank.json
        if (entry.uncompressedSize > limits.maxBankJsonBytes)
            return fail(BankStore::Error::ArchiveTooLarge,
                        text("The bank.json in the zip file is too large (at most ")
                            + juce::String(limits.maxBankJsonBytes / 1024) + " KB).");
        if (seen.contains(kBankFile, true))
            return invalid(text("The zip file contains a file twice: ") + name);
        seen.add(kBankFile);
        plan.bankJsonIndex = i;
        plan.bankJsonSize = entry.uncompressedSize;
    }

    if (total > limits.maxBytes)
        return fail(BankStore::Error::ArchiveTooLarge,
                    text("The zip file is too large when extracted (at most ")
                        + juce::String(limits.maxBytes / (1024 * 1024)) + " MB).");
    if (plan.bankJsonIndex < 0)
        return invalid(text("bank.json is missing from the zip file."));
    if (const auto problem = bankNameProblem(plan.top, {}); problem.isNotEmpty())
        return invalid(text("The bank folder in the zip file does not have a valid name: ") + problem);
    return {};
}

// Entpackt bank.json nach target und liest höchstens ein Byte mehr als deklariert: ein Eintrag, dessen
// Daten nicht zur deklarierten Größe passen (Zip-Bombe, die über ihre Größe lügt, oder beschädigtes
// Zip), wird abgelehnt.
BankStore::Result unpack(juce::ZipFile& zip, int index, juce::int64 size, const juce::File& target)
{
    const auto damaged = invalid(text("An entry of the zip file is corrupt: ") + zip.getEntry(index)->filename);
    std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(index));
    if (in == nullptr)
        return damaged;
    if (!target.getParentDirectory().createDirectory())
        return unpackFailed();
    juce::FileOutputStream out(target);
    if (out.failedToOpen())
        return unpackFailed();

    juce::HeapBlock<char> buffer(kCopyChunk);
    juce::int64 written = 0;
    for (;;)
    {
        const auto wanted = static_cast<int>(std::min<juce::int64>(kCopyChunk, size - written + 1));
        const int got = in->read(buffer, wanted);
        if (got <= 0)
            break;
        written += got;
        if (written > size)
            return damaged;
        if (!out.write(buffer, static_cast<size_t>(got)))
            return unpackFailed();
    }
    if (written != size)
        return damaged;
    out.flush();
    return out.getStatus().wasOk() ? BankStore::Result {} : unpackFailed();
}

// Der gewünschte Name oder "wanted (n)" (auf kMaxBankNameLength gekürzt), wenn eine Bank oder eine
// andere Datei ihn schon trägt. Leer, wenn bis kMaxNameCounter kein Zähler frei ist.
juce::String freeBankName(const BankStore& store, const juce::String& wanted)
{
    const auto existing = store.listBanks();
    for (int n = 1; n <= kMaxNameCounter; ++n)
    {
        const juce::String suffix = n == 1 ? juce::String() : " (" + juce::String(n) + ")";
        const auto candidate = wanted.substring(0, kMaxBankNameLength - suffix.length()) + suffix;
        if (bankNameProblem(candidate, existing).isEmpty() && !store.bankDir(candidate).exists())
            return candidate;
    }
    return {};
}

} // namespace

BankStore::Result exportBank(const BankStore& store, const juce::String& bank, const juce::File& zipFile)
{
    // Der Import lehnt einen obersten Ordner mit so einem Namen ab; ein von Hand angelegter Ordner kann ihn tragen.
    if (const auto problem = bankNameProblem(bank, {}); problem.isNotEmpty())
        return fail(BankStore::Error::InvalidName, problem);
    const auto bankFile = store.bankDir(bank).getChildFile(kBankFile);
    const auto parsed = store.readBank(bank);
    if (auto r = BankStore::checkParsed(bankFile, parsed); !r.ok())
        return r;

    juce::ZipFile::Builder builder;
    builder.addFile(bankFile, kCompressionLevel, bank + "/" + kBankFile);

    // Neben zipFile geschrieben und am Ende darüber verschoben; der Destruktor entfernt es sonst.
    juce::TemporaryFile temp(zipFile);
    bool written = false;
    {
        juce::FileOutputStream out(temp.getFile());
        if (out.openedOk() && builder.writeToStream(out, nullptr))
        {
            out.flush();
            written = out.getStatus().wasOk();
        }
    }
    if (!written || !temp.overwriteTargetFileWithTemporary())
        return fail(BankStore::Error::WriteFailed, text("The zip file could not be written."));
    return {};
}

BankStore::Result importBank(BankStore& store, const juce::File& zipFile, juce::String& importedName,
                             const ArchiveLimits& limits)
{
    if (!zipFile.existsAsFile())
        return invalid(text("The zip file is empty or cannot be read."));
    juce::ZipFile zip(zipFile);
    ArchivePlan plan;
    if (auto r = planImport(zip, limits, plan); !r.ok())
        return r;

    // Entpackt wird nach <root>/.import/bank: eine Ebene tiefer als eine Bank, listBanks() sieht es nie.
    const auto root = store.root();
    if (!root.createDirectory())
        return unpackFailed();
    const auto temp = root.getNonexistentChildFile(".import", "", false);
    const juce::ScopeGuard removeTemp { [&] { temp.deleteRecursively(); } };
    const auto staging = temp.getChildFile("bank");
    if (!staging.createDirectory())
        return unpackFailed();
    if (auto r = unpack(zip, plan.bankJsonIndex, plan.bankJsonSize, staging.getChildFile(kBankFile)); !r.ok())
        return r;

    const auto parsed = bankFromJson(staging.getChildFile(kBankFile).loadFileAsString());
    if (parsed.tooNew)
        return fail(BankStore::Error::BankTooNew,
                    text("The bank comes from a newer version of Dubgedrifted and cannot be imported."));
    if (!parsed.bank)
        return fail(BankStore::Error::BankUnreadable, text("The bank.json in the zip file is corrupt."));

    // freeBankName liefert nur einen Namen, den nichts benutzt: moveFileTo würde ein vorhandenes Ziel löschen.
    const auto name = freeBankName(store, plan.top);
    if (name.isEmpty() || !staging.moveFileTo(store.bankDir(name)))
        return unpackFailed();
    importedName = name;
    return {};
}

} // namespace dd
