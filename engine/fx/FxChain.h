#pragma once
#include <array>
#include <cstdint>
#include "engine/fx/DelayBlock.h"
#include "engine/fx/FilterBlock.h"
#include "engine/fx/Limiter.h"
#include "engine/fx/OutputStage.h"
#include "engine/fx/SpaceBlock.h"
#include "engine/fx/TextureBlock.h"

namespace dd {

enum class FxBlock { Filter, Texture, Delay, Space };
using FxOrder = std::array<FxBlock, 4>;

constexpr FxOrder defaultFxOrder()
{
    return { FxBlock::Filter, FxBlock::Texture, FxBlock::Delay, FxBlock::Space };
}

// true, wenn die vier Einträge eine Permutation aller Blöcke sind.
bool isValidFxOrder(const FxOrder& order);

// Effektkette: vier Blöcke in freier Reihenfolge, dann OutputStage, dann Limiter (immer zuletzt).
//
// Alle Blöcke laufen immer durch (auch bei Bypass und während einer Umschaltung), ihr Zustand
// bleibt also lebendig und Delay-/Reverb-Fahnen klingen über Umschaltungen hinweg weiter.
// - Reihenfolge: setOrder mit anderer gültiger Reihenfolge löst ein Ducking des Kettenausgangs aus
//   (40 ms linear auf 0, Tausch exakt beim Sample mit Gain 0, 40 ms linear auf 1). Ungültige
//   Reihenfolge -> Standard. Ein weiteres setOrder währenddessen aktualisiert nur das Ziel
//   (nach dem Tausch startet es ein weiteres Duck, sobald das laufende beendet ist).
// - Bypass: pro Block Wet/Dry-Crossfade über 20 ms; vollständig umgangen ist der Stufenausgang
//   bit-identisch zum Stufeneingang.
// - Sanitising: nicht-endliche Eingangssamples werden zu 0. Liefert ein Block nicht-endliche
//   Samples, wird er zurückgesetzt, seine Stufe gibt für diesen Teilblock (<= kChunk Samples) den
//   Eingang durch und nonFiniteEvents() zählt hoch. (Nur in diesem Fehlerfall hängt das Ergebnis
//   von der Blockgröße ab.)
// Alles läuft pro Sample bzw. in festen Teilblöcken; keine Allokation, keine Locks.
class FxChain
{
public:
    // Stream-IDs für Rng::derive(seed, id); öffentlich, damit Tests Referenzblöcke identisch seeden können.
    static constexpr std::uint32_t kDelayStream = 0xD1u;
    static constexpr std::uint32_t kSpaceStream = 0x5Au;

    virtual ~FxChain() = default;
    void prepare(double sampleRate, std::uint32_t seed);

    FilterBlock& filter() { return filter_; }
    TextureBlock& texture() { return texture_; }
    DelayBlock& delay() { return delay_; }
    SpaceBlock& space() { return space_; }
    OutputStage& output() { return output_; }

    void setOrder(const FxOrder& order);
    // Setzt die Reihenfolge sofort, ohne Ducking (nur direkt nach prepare, z.B. beim Laden).
    void setOrderImmediate(const FxOrder& order);
    FxOrder order() const { return order_; }
    void setBypass(FxBlock block, bool bypassed);

    void process(float* l, float* r, int n);

    std::uint64_t nonFiniteEvents() const { return nonFinite_; }

protected:
    // Testhaken: ein abgeleiteter Test kann hier einen Block vergiften.
    virtual void runBlock(FxBlock block, float* l, float* r, int n);

private:
    static constexpr int kChunk = 64;

    void processSegment(float* l, float* r, int n);
    void runStage(FxBlock block, float* l, float* r, int n);
    void resetBlock(FxBlock block);

    FilterBlock filter_;
    TextureBlock texture_;
    DelayBlock delay_;
    SpaceBlock space_;
    OutputStage output_;
    Limiter limiter_;

    FxOrder order_ = defaultFxOrder();
    FxOrder pending_ = defaultFxOrder();

    // Duck: duckPos_ < 0 = inaktiv, sonst Sample-Index 0..2*duckLen_ (inklusive).
    int duckLen_ = 1920;
    int duckPos_ = -1;

    std::array<bool, 4> bypassed_ {};
    std::array<float, 4> activeGain_ { 1.0f, 1.0f, 1.0f, 1.0f }; // 1 = Block aktiv, 0 = umgangen
    float bypassStep_ = 1.0f / 960.0f;

    std::array<float, kChunk> dryL_ {}, dryR_ {};
    std::uint64_t nonFinite_ = 0;
};

} // namespace dd
