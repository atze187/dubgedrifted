// Feindliche, riesige Zeichenketten in bank.json dürfen das Lesen nicht aufhalten (Review Runde 1).
// juce::String hängt zeichenweise quadratisch an: jedes Feld muss vor dem Säubern gekürzt werden.
#include <catch2/catch_test_macros.hpp>
#include <juce_core/juce_core.h>
#include "plugin/presets/BankFormat.h"
#include "tests/plugin/BankTestUtil.h"

using namespace dd;

namespace {

constexpr int kHuge = 4 * 1024 * 1024; // 4 MB in einem Feld
// Generous bound for slow shared CI runners; the old quadratic code needed more than 60 s, so 10 s still discriminates.
constexpr double kBoundMs = 10000.0;

double millisNow() { return juce::Time::getMillisecondCounterHiRes(); }

// bank.json mit einem Preset, dessen JSON-Felder (bereits mit Anführungszeichen) frei vorgegeben sind.
juce::String bankWith(const juce::String& fields)
{
    return "{\"version\":1,\"presets\":[{" + fields + "}]}";
}

juce::String quoted(const juce::String& s) { return "\"" + s + "\""; }

} // namespace

TEST_CASE("multi megabyte strings in any field are bounded in time", "[bank][format][hardening]")
{
    const auto huge = juce::String::repeatedString("n", kHuge);
    const auto spaces = juce::String::repeatedString(" ", kHuge) + "x"; // wird erst nach dem Trimmen kurz
    const auto controls = juce::String::repeatedString("\\u0001", kHuge / 6);

    struct Case
    {
        const char* what;
        juce::String json;
    };
    const Case cases[] = {
        { "name", bankWith("\"name\":" + quoted(huge)) },
        { "name of spaces", bankWith("\"name\":" + quoted(spaces)) },
        { "name of control characters", bankWith("\"name\":" + quoted(controls + "ok")) },
        { "author", bankWith("\"name\":\"P\",\"author\":" + quoted(huge)) },
        { "author of control characters", bankWith("\"name\":\"P\",\"author\":" + quoted(controls)) },
        { "description", bankWith("\"name\":\"P\",\"description\":" + quoted(huge)) },
        { "description of control characters", bankWith("\"name\":\"P\",\"description\":" + quoted(controls)) },
        { "category", bankWith("\"name\":\"P\",\"category\":" + quoted(huge)) },
        { "tag", bankWith("\"name\":\"P\",\"tags\":[" + quoted(huge) + "," + quoted(spaces) + "]") },
        { "parameter id", bankWith("\"name\":\"P\",\"parameters\":{" + quoted(huge) + ":1}") },
        { "parameter string value", bankWith("\"name\":\"P\",\"parameters\":{\"a\":" + quoted(huge) + "}") },
        { "nks id", bankWith("\"name\":\"P\",\"nksPages\":[[" + quoted(huge) + "]]") },
        { "state group name",
          bankWith("\"name\":\"P\",\"state\":{\"type\":\"DubgedriftedState\",\"children\":[{\"type\":\"Groups\",\"children\":["
                   "{\"type\":\"Group\",\"props\":{\"index\":0,\"name\":" + quoted(huge) + "}},"
                   "{\"type\":\"Group\",\"props\":{\"index\":1,\"name\":" + quoted(spaces) + "}}]}]}") },
        { "state order string",
          bankWith("\"name\":\"P\",\"state\":{\"type\":\"DubgedriftedState\",\"children\":[{\"type\":\"Fx\",\"props\":{\"order\":"
                   + quoted(huge) + "}}]}") },
        { "state seed string",
          bankWith("\"name\":\"P\",\"state\":{\"type\":\"DubgedriftedState\",\"props\":{\"seed\":" + quoted(huge) + "}}") },
        { "state type name", bankWith("\"name\":\"P\",\"state\":{\"type\":" + quoted(huge) + "}") },
    };
    for (const auto& c : cases)
    {
        INFO("field " << c.what);
        const auto t0 = millisNow();
        const auto r = bankFromJson(c.json);
        const auto elapsed = millisNow() - t0;
        CHECK(elapsed < kBoundMs);
        CHECK(r.bank.has_value()); // gültiges JSON: nie ein Absturz, höchstens ein übersprungener Eintrag
    }
}

TEST_CASE("a huge preset name is cut to the limit and still counts as a valid name", "[bank][format][hardening]")
{
    const auto t0 = millisNow();
    const auto r = bankFromJson(bankWith("\"name\":" + quoted(juce::String::repeatedString("n", kHuge))));
    CHECK(millisNow() - t0 < kBoundMs);
    REQUIRE(r.bank.has_value());
    REQUIRE(r.bank->presets.size() == 1);
    CHECK(r.bank->presets[0].name == juce::String::repeatedString("n", kMaxPresetNameLength));

    // Auch die Hilfsfunktionen für Namen, die der Aufrufer liefert (Dialog, Import).
    const auto huge = juce::String::repeatedString("n", kHuge);
    const auto t1 = millisNow();
    CHECK(sanitizeName(huge, kMaxPresetNameLength).length() == kMaxPresetNameLength);
    CHECK(presetNameProblem(huge, Bank {}).isNotEmpty()); // zu lang
    CHECK(presetNameProblem(juce::String::repeatedString(" ", kHuge), Bank {}).isNotEmpty()); // leer
    CHECK(bankNameProblem(huge, {}).isNotEmpty());
    CHECK(sanitizeTags(juce::StringArray { huge, huge + "x" }).size() == 1);
    CHECK(sanitizePreset([&] { auto p = ddtest::makePreset("P"); p.author = huge; p.description = huge; return p; }())
              .author.length() == kMaxAuthorLength);
    CHECK(millisNow() - t1 < kBoundMs);
}
