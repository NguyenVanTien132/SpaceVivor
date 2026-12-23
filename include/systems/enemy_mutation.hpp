#pragma once

#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/physics.hpp"
#include "data/data_types.hpp"

#include <cstdint>

// Enemy mutations. The logic operates on plain component values rather than on
// an entity, so it can be applied to the local components that
// SpawnDirector::doSpawn builds before its deferred .set<>() calls. Flecs
// defers structural writes while a system runs, which means reading a freshly
// acquired pooled entity back would return stale pool defaults.

enum class EnemyMutationKind : uint8_t {
    Dash,
    Ranged,
    Stats,
};

constexpr uint8_t MutationBit(EnemyMutationKind kind) {
    return static_cast<uint8_t>(1u << static_cast<unsigned>(kind));
}

// Selects a missing mutation using configured weights. Once all three effects
// exist, Stats is always selected so repeated applications keep increasing stats.
// Kinds whose bit is set in blockedMask are treated as unavailable (for example
// Ranged while the concurrent-shooter cap is reached).
EnemyMutationKind SelectNextEnemyMutation(const EnemyMutationState& state, const BossAbilitiesConfigData& cfg,
                                          uint64_t& rng, uint8_t blockedMask = 0);

struct EnemyMutationView {
    AIState& ai;
    HPComponent& hp;
    HitboxComponent& hitbox;
    EnemyMutationState& state;
};

// Applies one mutation. Returns true when the Dash mutation was applied, in
// which case the caller must also add HollowTag to the entity.
bool ApplyEnemyMutation(EnemyMutationKind kind, const BossAbilitiesConfigData& cfg, const EnemyData& hollow,
                        const EnemyData& gamma, EnemyMutationView target);

// Tint for a mutated enemy. Returns false when the state carries no mutation
// and the enemy keeps its archetype colour.
bool EnemyMutationTint(const EnemyMutationState& state, uint8_t& r, uint8_t& g, uint8_t& b);
