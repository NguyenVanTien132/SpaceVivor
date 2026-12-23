#pragma once

// Private to the hazard system sources (hazard_*.cpp); not part of the public API.

#include "systems/hazard_system.hpp"

#include "components/combat.hpp"
#include "components/hazards.hpp"
#include "components/physics.hpp"
#include "components/transform.hpp"
#include "core/math_constants.hpp"
#include "core/pool_manager.hpp"
#include "core/xorshift64.hpp"
#include "data/data_registry.hpp"

#include <algorithm>
#include <cstdint>

namespace hazard_detail {

inline constexpr int kMaxAsteroids = 30; // pool capacity; the live cap comes from HazardTuningData
// Cap on the pull that all black holes together put on one body.
inline constexpr float kMaxCombinedAcceleration = 3600.f;

inline float clamp01(float value) {
    return std::clamp(value, 0.f, 1.f);
}

inline float lengthSquared(float x, float y) {
    return x * x + y * y;
}

inline bool canMutateThisFrame(const flecs::world& world) {
    return world.delta_time() > 0.f;
}

inline HazardSystemState& hazardState(flecs::world& world) {
    return world.ensure<HazardSystemState>();
}

inline float randomRange(HazardSystemState& state, float minimum, float maximum) {
    return minimum + randF(state.randomState) * (maximum - minimum);
}

int threatLevelNow();
// Live asteroid cap: ramps with threat level, never above the configured/pool maximum.
int asteroidCap();

void releaseHazardEntity(flecs::world& world, flecs::entity entity, PoolType type);
int countActiveHazards(flecs::world& world, PoolType type);
int countBlackHolesOwnedBy(flecs::world& world, HazardOwner owner);

// Spawning (hazard_spawn.cpp).
flecs::entity spawnAsteroidInternal(flecs::world& world, float x, float y, float directionRadians, float speed);
flecs::entity spawnBlackHoleInternal(flecs::world& world, float x, float y);

// Damage and explosions (hazard_damage.cpp).
void damageTarget(flecs::world& world, flecs::entity target, float rawDamage, const HazardKillOutcome& outcome);
void processMineExplosion(flecs::world& world, flecs::entity mineEntity, MineHazard& mine,
                          const TransformComponent& position);
void processBlackHoleExplosion(flecs::world& world, BlackHoleHazard& hole, const TransformComponent& position);

struct AsteroidCombatQueries {
    flecs::query<TransformComponent, const HitboxComponent, VelocityComponent, AsteroidHazard> pairs;
    flecs::query<const TransformComponent, const HitboxComponent, AsteroidHazard> asteroids;
    flecs::query<const TransformComponent, const HitboxComponent, HPComponent> players;
};

// Asteroid collisions (hazard_asteroids.cpp).
void updateAsteroidPairs(const AsteroidCombatQueries& queries);
void updateAsteroidContacts(flecs::world& world, const AsteroidCombatQueries& queries, float dt);

} // namespace hazard_detail
