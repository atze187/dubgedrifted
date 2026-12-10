#pragma once
#include <array>
#include <cstdint>
#include "engine/Rng.h"

namespace dd {

// Langsamer Random Walk als Modulationsquelle (spec 4.1, Drift). Eine Instanz; die Engine
// legt vier an. Ausgang -range..+range, glatt, bleibt strikt im Bereich (tanh-Formung)
// und klebt nicht an den Raendern. Echtzeitfest: keine Allokation, keine Locks, alles pro Sample.
class Drift
{
public:
    static constexpr float kMinRateHz = 0.0005f;
    static constexpr float kMaxRateHz = 20.0f;

    // Setzt den Zustand zurueck und leitet den Zufallsstrom aus seed ab. Parameter bleiben erhalten.
    void prepare(double sampleRate, std::uint32_t seed);
    // rateHz: Grenzfrequenz-Skala des Walks, range: 0..1 (Ausgangsspanne), smoothing: 0..1
    // (0 = Grenzfrequenz = Rate, 1 = zehnmal langsamer, also glatter). Nicht endliche Werte
    // werden ignoriert (der vorige gueltige Wert bleibt), alles andere wird begrenzt.
    void setParams(float rateHz, float range, float smoothing);
    float process(); // ein Sample, -range..+range

private:
    void updateFilter();

    double sr_ = 48000.0;
    float rateHz_ = 0.1f, range_ = 1.0f, smoothing_ = 0.0f;
    bool dirty_ = true;
    double coeff_ = 0.0;
    double gain_ = 0.0;
    std::array<double, 3> walk_{};
    Rng rng_{1};
};

} // namespace dd
