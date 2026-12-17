#pragma once
#include <vector>

namespace dd {

// Nächstgrößere Primzahl per Tabelle. build() alloziert und gehört in prepare; bei unverändertem
// Limit tut es nichts (prepare läuft bei einem Preset-Wechsel auf dem Audiothread). next() ist
// innerhalb der Tabelle O(1) und fällt außerhalb auf Probedivision zurück.
class PrimeTable
{
public:
    void build(int limit);
    int next(int v) const; // kleinste Primzahl >= v
    const int* data() const { return next_.data(); }

private:
    std::vector<int> next_; // next_[v] = kleinste Primzahl >= v, 0 = keine innerhalb des Limits
};

} // namespace dd
