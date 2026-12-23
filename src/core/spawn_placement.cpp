#include "core/spawn_placement.hpp"

#include "core/math_constants.hpp"
#include "core/xorshift64.hpp"

#include <cmath>

SpawnPlacementResult PickSpawnPlacement(const SpawnPlacementInput& input, uint64_t& rng) {
    const float camDiag = std::sqrt(input.camHalfW * input.camHalfW + input.camHalfH * input.camHalfH);
    const float innerR = camDiag + input.dna.annularInnerBuffer;
    const float outerR = innerR + input.dna.annularOuterExtra;

    const float velLen = std::sqrt(input.playerVx * input.playerVx + input.playerVy * input.playerVy);
    const float biasAngle = (velLen > 1.f) ? std::atan2(input.playerVy, input.playerVx) : 0.f;
    const float biasStrength = (velLen > 1.f) ? input.dna.directionalBias : 0.f;

    constexpr int kCandidateCount = 12;
    float angles[kCandidateCount];
    float weights[kCandidateCount];
    float totalWeight = 0.f;

    uint64_t localRng = rng ^ (static_cast<uint64_t>(static_cast<int64_t>(input.playerX) * 73856093LL) ^
                               static_cast<uint64_t>(static_cast<int64_t>(input.playerY) * 19349669LL));

    for (int i = 0; i < kCandidateCount; ++i) {
        angles[i] = randF(localRng) * kTwoPi;
        const float diff = angles[i] - biasAngle;
        // Clamp to >=0: a data-driven directionalBias > 1 would otherwise make the
        // weight negative and corrupt the weighted pick below.
        weights[i] = std::fmax(0.f, 1.f + biasStrength * std::cos(diff));
        totalWeight += weights[i];
    }

    // Multiply by (1 - epsilon) to avoid roll == totalWeight edge case
    // where floating-point equality means no candidate matches and chosen defaults to 0.
    const float roll = randF(localRng) * totalWeight * (1.f - 1e-6f);
    float cumulative = 0.f;
    int chosen = 0;
    for (int i = 0; i < kCandidateCount; ++i) {
        cumulative += weights[i];
        if (roll <= cumulative) {
            chosen = i;
            break;
        }
    }

    const float radius = innerR + randF(localRng) * (outerR - innerR);
    rng = localRng;
    return {
        input.playerX + radius * std::cos(angles[chosen]),
        input.playerY + radius * std::sin(angles[chosen]),
    };
}
