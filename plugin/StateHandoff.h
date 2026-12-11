#pragma once
#include <array>
#include <atomic>

namespace dd {

// Lock-freier Dreifachpuffer für genau einen Schreiber und genau einen Leser (wait-free auf beiden
// Seiten, keine Allokation). Der Schreiber füllt writeBuffer() und ruft publish(); der Leser ruft
// consume() und liest danach readBuffer(). Der Leser sieht immer einen vollständig geschriebenen
// Stand (nie einen halb geschriebenen), Zwischenstände dürfen übersprungen werden.
//
// Die drei Puffer wechseln nur über einen atomaren Index den Besitzer: der Schreiber fasst nur
// seinen Schreibpuffer an, der Leser nur seinen Lesepuffer. Damit laufen auch Zuweisung und
// Freigabe von Membern mit Heap-Daten (z.B. juce::String) ausschließlich auf der Schreiberseite.
// Mehrere Schreiber-Threads müssen sich selbst gegenseitig ausschließen (der Prozessor tut das mit
// einem Lock auf der Message-Seite, nie im Audio-Thread).
template <class T>
class TripleBuffer
{
public:
    // Schreiberseite
    T& writeBuffer() { return buffers_[back_]; }
    void publish()
    {
        back_ = middle_.exchange(back_ | kDirty, std::memory_order_acq_rel) & kIndexMask;
    }

    // Leserseite: true, wenn seit dem letzten consume() ein neuer Stand veröffentlicht wurde.
    bool consume()
    {
        if ((middle_.load(std::memory_order_relaxed) & kDirty) == 0)
            return false;
        front_ = middle_.exchange(front_, std::memory_order_acq_rel) & kIndexMask;
        return true;
    }
    const T& readBuffer() const { return buffers_[front_]; }

private:
    static constexpr unsigned kIndexMask = 3u;
    static constexpr unsigned kDirty = 4u;

    std::array<T, 3> buffers_{};
    std::atomic<unsigned> middle_{1u};
    unsigned back_ = 0u;  // gehört dem Schreiber
    unsigned front_ = 2u; // gehört dem Leser
};

} // namespace dd
