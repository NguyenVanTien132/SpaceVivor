#pragma once

#include <cstdint>

// XorShift64 — fast 64-bit PRNG for gameplay randomness (spawn, weapons, effects).
// Each call site owns its own seed state; pass by reference.
inline uint64_t xorshift64(uint64_t& s) {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
}

// Returns a uniform float in [0, 1) derived from the given 64-bit state.
inline float randF(uint64_t& s) {
    return static_cast<float>(xorshift64(s) & 0x00FFFFFF) / 16777216.f;
}
