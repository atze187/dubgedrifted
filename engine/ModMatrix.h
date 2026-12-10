#pragma once
#include <array>
#include "engine/ModIds.h"

namespace dd {

constexpr int kNumSlots = 32;
constexpr int kSlotsPerGroup = 8;

struct ModSlot
{
    bool on = false;
    Source source = Source::None;
    Target target = Target::Count;
    float amount = 0.0f;               // -1..+1
    Source amountMod = Source::None;   // optional: skaliert amount mit clamp(Quelle als 0..1, 0, 1)
    bool bipolarSource = false;        // unipolare Quelle v -> 2v-1
};

using SourceValues = std::array<float, static_cast<int>(Source::Count)>;
using TargetValues = std::array<float, static_cast<int>(Target::Count)>;

// 32 Routings, in 4 Gruppen zu je 8 schaltbar (spec 4.4). evaluate() ist allokationsfrei, O(32),
// summiert pro Ziel und klemmt nicht (das macht der Verbraucher).
class ModMatrix
{
public:
    void setSlot(int i, const ModSlot& s);
    const ModSlot& slot(int i) const;
    void setGroupEnabled(int group, bool enabled);

    // Addiert auf out (der Aufrufer nullt vorher).
    void evaluate(const SourceValues& in, TargetValues& out) const;

private:
    std::array<ModSlot, kNumSlots> slots_{};
    std::array<bool, kNumSlots / kSlotsPerGroup> groupOn_{true, true, true, true};
};

} // namespace dd
