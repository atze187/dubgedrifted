#include "engine/Sync.h"
#include <algorithm>
#include <cmath>

namespace dd {

namespace {
constexpr int kBaseCount = 12;
constexpr int kCount = kBaseCount * 3;

// Grundlaengen in Viertelnoten, aufsteigend (4/4-Takt).
constexpr double kBaseQuarters[kBaseCount] = {0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0, 128.0, 256.0};

// Faktoren der Varianten: normal, punktiert, Triole.
constexpr double kFlavourFactor[3] = {1.0, 1.5, 2.0 / 3.0};

constexpr const char* kNames[kCount] = {
    "1/32",    "1/32.",    "1/32T",    "1/16",    "1/16.",    "1/16T",    "1/8",     "1/8.",     "1/8T",
    "1/4",     "1/4.",     "1/4T",     "1/2",     "1/2.",     "1/2T",     "1 Bar",   "1 Bar.",   "1 Bar T",
    "2 Bars",  "2 Bars.",  "2 Bars T", "4 Bars",  "4 Bars.",  "4 Bars T", "8 Bars",  "8 Bars.",  "8 Bars T",
    "16 Bars", "16 Bars.", "16 Bars T", "32 Bars", "32 Bars.", "32 Bars T", "64 Bars", "64 Bars.", "64 Bars T"};

int clampIndex(int index) { return std::clamp(index, 0, kCount - 1); }
} // namespace

double syncQuarterNotes(SyncDivision d)
{
    const int i = clampIndex(d.index);
    return kBaseQuarters[i / 3] * kFlavourFactor[i % 3];
}

double syncSeconds(SyncDivision d, double bpm)
{
    if (!std::isfinite(bpm) || bpm <= 0.0)
        return 0.0;
    return syncQuarterNotes(d) * 60.0 / bpm;
}

int syncDivisionCount() { return kCount; }

const char* syncDivisionName(int index) { return kNames[clampIndex(index)]; }

} // namespace dd
