#pragma once

#include "data/data_types.hpp"
#include "flecs.h"
#include <cstdint>
#include <vector>
#include "components/hazards.hpp"
#include "components/physics.hpp"
#include "components/transform.hpp"

using ProjectileAsteroidQuery = flecs::query<const TransformComponent, const HitboxComponent, AsteroidHazard>;
struct ProjectileContact {
    flecs::entity_t id;
    float t, nx, ny;
};
bool ProjectileCircleContact(float x, float y, float dx, float dy, float radius, float& t);
// Per-frame copy of the live asteroids, taken once so projectile loops do not re-query them.
struct AsteroidSnapshot {
    flecs::entity_t id;
    float x, y, startX, startY, radius;
    bool hasSegment;
};
void SnapshotAsteroids(const ProjectileAsteroidQuery& rocks, std::vector<AsteroidSnapshot>& out);
// Appends every asteroid a projectile sweeping (sx,sy) -> (sx+travelX,sy+travelY) touches this frame.
void AppendAsteroidContacts(const std::vector<AsteroidSnapshot>& rocks, float sx, float sy, float travelX,
                            float travelY, float radius, bool swept, float fraction,
                            std::vector<ProjectileContact>& contacts);
void DamageAsteroidProjectile(flecs::entity rock, float damage, float x, float y);

void RegisterBulletHitSystem(flecs::world& world);

// Returns the fraction of incoming damage that reaches an enemy after its
// dash-only damage reduction is applied.
float EnemyDashDamageMultiplier(bool isBoss, bool isDashing, const EnemyDashDamageReductionData& config);

// True while an enemy is mid-dash (boss charge or Hollow dash phase).
bool IsEnemyDashing(flecs::entity enemy);

// Single source of truth for the fraction of incoming damage an enemy takes;
// every enemy damage site multiplies by this. Returns 1 for non-enemies.
float EnemyDamageTakenMultiplier(flecs::entity enemy);

// Reset per-run bullet-hit RNG state. Call from ResetGameForNewRun().
void ResetBulletHitSystemState(uint64_t seed = 0xC0FFEE12345678ABULL);
