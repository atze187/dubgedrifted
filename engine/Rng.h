#pragma once
#include <cstdint>

namespace dd {

// Small deterministic xorshift32 generator. No global state, no allocation.
struct Rng
{
    explicit Rng(std::uint32_t seed) : state_(derive(seed, 0)) {}

    // 0..1
    float next01()
    {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return static_cast<float>(state_) / 4294967295.0f;
    }

    // -1..1
    float nextBipolar() { return next01() * 2.0f - 1.0f; }

    // Derives a non-zero stream seed from a preset seed (same mixing as dubgefahren Lfo::reset).
    static std::uint32_t derive(std::uint32_t presetSeed, std::uint32_t stream)
    {
        std::uint32_t z = presetSeed + 0x9E3779B9u * (stream + 1u);
        z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
        z = (z ^ (z >> 13)) * 0xC2B2AE35u;
        z ^= z >> 16;
        return z == 0 ? 1u : z;
    }

private:
    std::uint32_t state_;
};

} // namespace dd
