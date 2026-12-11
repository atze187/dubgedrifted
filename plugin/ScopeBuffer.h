#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace dd {

// Lock-free single-producer / single-consumer ring of stereo float frames (audio thread -> UI).
// The capacity is fixed at construction (rounded up to a power of two); push() and read() never
// allocate, never lock and never wait.
//
// Overflow drops the OLDEST data: the producer only ever advances its own write counter and
// overwrites the oldest frames; the consumer notices after the fact that frames it was about to read
// (or has just copied) were overwritten and skips them. Samples are relaxed atomics, so a frame that is
// overwritten while it is copied is a defined (and discarded) read, not a data race. Frames come out in
// order, without torn frames; after an overrun there is a gap, the newest frames are always kept.
class ScopeBuffer
{
public:
    explicit ScopeBuffer(int capacityFrames = 16384)
        : capacity_(roundUp(static_cast<std::size_t>(std::max(capacityFrames, 2)))), mask_(capacity_ - 1),
          left_(new std::atomic<float>[capacity_]), right_(new std::atomic<float>[capacity_])
    {
        for (std::size_t i = 0; i < capacity_; ++i)
        {
            left_[i].store(0.0f, std::memory_order_relaxed);
            right_[i].store(0.0f, std::memory_order_relaxed);
        }
    }

    int capacity() const { return static_cast<int>(capacity_); }

    // Audio thread (one producer only). A null r means mono (l is used for both).
    void push(const float* l, const float* r, int n)
    {
        if (l == nullptr || n <= 0)
            return;
        std::uint64_t w = write_.load(std::memory_order_relaxed);
        int skip = 0;
        if (static_cast<std::size_t>(n) > capacity_) // more than fits: only the newest frames matter
        {
            skip = n - static_cast<int>(capacity_);
            w += static_cast<std::uint64_t>(skip);
        }
        // Announce the new end before overwriting, so the consumer can tell which old frames are in flux
        // (seqlock pattern: claim, release fence, data, publish).
        claimed_.store(w + static_cast<std::uint64_t>(n - skip), std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (int i = skip; i < n; ++i, ++w)
        {
            const std::size_t at = static_cast<std::size_t>(w) & mask_;
            left_[at].store(l[i], std::memory_order_relaxed);
            right_[at].store(r != nullptr ? r[i] : l[i], std::memory_order_relaxed);
        }
        write_.store(w, std::memory_order_release);
    }

    // UI thread (one consumer only). Copies up to maxN of the oldest unread frames, returns the count.
    int read(float* l, float* r, int maxN)
    {
        if (l == nullptr || r == nullptr || maxN <= 0)
            return 0;
        const std::uint64_t w = write_.load(std::memory_order_acquire);
        std::uint64_t from = std::max(read_, w > capacity_ ? w - capacity_ : 0);
        const int n = static_cast<int>(std::min<std::uint64_t>(w - from, static_cast<std::uint64_t>(maxN)));
        if (n <= 0)
        {
            read_ = from;
            return 0;
        }
        for (int i = 0; i < n; ++i)
        {
            const std::size_t at = static_cast<std::size_t>(from + static_cast<std::uint64_t>(i)) & mask_;
            l[i] = left_[at].load(std::memory_order_relaxed);
            r[i] = right_[at].load(std::memory_order_relaxed);
        }
        // Frames below w2 - capacity may have been overwritten while we copied: drop them.
        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint64_t w2 = claimed_.load(std::memory_order_relaxed);
        const std::uint64_t oldestValid = w2 > capacity_ ? w2 - capacity_ : 0;
        int lost = 0;
        if (oldestValid > from)
            lost = static_cast<int>(std::min<std::uint64_t>(oldestValid - from, static_cast<std::uint64_t>(n)));
        read_ = from + static_cast<std::uint64_t>(n);
        if (lost > 0)
        {
            std::copy(l + lost, l + n, l);
            std::copy(r + lost, r + n, r);
        }
        return n - lost;
    }

    // Frames waiting (UI thread; an estimate while the producer runs).
    int available() const
    {
        const std::uint64_t w = write_.load(std::memory_order_acquire);
        const std::uint64_t from = std::max(read_, w > capacity_ ? w - capacity_ : 0);
        return static_cast<int>(w - from);
    }

private:
    static std::size_t roundUp(std::size_t v)
    {
        std::size_t p = 2;
        while (p < v)
            p <<= 1;
        return p;
    }

    const std::size_t capacity_, mask_;
    std::unique_ptr<std::atomic<float>[]> left_, right_;
    std::atomic<std::uint64_t> write_{0};   // frames fully written
    std::atomic<std::uint64_t> claimed_{0}; // frames written or being written
    char pad_[48] = {}; // keeps the producer and consumer counters on separate cache lines
    std::uint64_t read_ = 0; // consumer only
};

} // namespace dd
