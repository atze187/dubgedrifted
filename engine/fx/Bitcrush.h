#pragma once

namespace dd {

// Bitcrusher (Stereo, beide Kanäle teilen den Halte-Phasenakkumulator).
// - Haltezeit 1..64 Samples als Bruchteil: Akkumulator zählt pro Sample 1 herunter, bei <= 0 wird
//   ein neuer Wert übernommen und die Haltezeit addiert. Kein Rundungssprung bei Modulation.
// - Bit-Tiefe 1..16 stetig: Überblendung zweier benachbarter ganzzahliger Tiefen (Mid-Tread,
//   daher bleibt 0 exakt 0). Quantisiert wird beim Ausgeben, die Tiefe wirkt also pro Sample.
// - crushMix: Dry/Wet nur des Crushers. Kein Oversampling (Aliasing ist gewollt).
class Bitcrush
{
public:
    void reset();
    void process(float& l, float& r, float bits, float holdSamples, float crushMix);

private:
    double phase_ = 0.0;
    float heldL_ = 0.0f;
    float heldR_ = 0.0f;
    // Cache der Stufen fuer die zuletzt benutzte Bit-Tiefe (exp2 nur bei Aenderung).
    float cachedBits_ = -1.0f;
    float half0_ = 1.0f, half1_ = 1.0f, frac_ = 0.0f;
};

} // namespace dd
