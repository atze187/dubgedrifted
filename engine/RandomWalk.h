#pragma once
#include <array>
#include <cmath>

namespace dd {

// Gemeinsame Bausteine fuer langsame, gefilterte Zufallssignale (Random Walk).
// Genutzt von Lfo (Relative Randomness) und Drift.

// Drei gleiche Einpol-Tiefpaesse hintereinander (aus dubgefahren TapeDelay): das Zufallssignal
// faellt oberhalb der Grenzfrequenz mit 18 dB/Okt. ab, der Verlauf ist glatt und sprungfrei.
// In double, weil bei sehr kleinen Raten der Koeffizient bei etwa 1e-8 liegt.
inline double cascade3(std::array<double, 3>& st, double coeff, double x)
{
    st[0] += coeff * (x - st[0]);
    st[1] += coeff * (st[0] - st[1]);
    st[2] += coeff * (st[1] - st[2]);
    return st[2];
}

// Verstaerkung, die gleichverteiltes Rauschen (Std 0,577) nach cascade3 auf Std 0,5 bringt.
// Varianz der Kaskade: a^6 * (1 + 4q + q^2) / (1 - q)^5 mit q = (1 - a)^2.
inline double randomWalkGain(double a)
{
    const double q = (1.0 - a) * (1.0 - a);
    const double oneMinusQ = a * (2.0 - a);
    const double variance = std::pow(a, 6.0) * (1.0 + 4.0 * q + q * q) / std::pow(oneMinusQ, 5.0);
    return 0.5 / (0.5774 * std::sqrt(variance));
}

} // namespace dd
