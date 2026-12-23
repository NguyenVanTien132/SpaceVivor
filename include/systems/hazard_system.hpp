#pragma once

#include "flecs.h"
#include <cstdint>
#include <vector>

struct TransformComponent;
struct HitboxComponent;
struct AsteroidHazard;
struct MineHazard;
struct BlackHoleHazard;
struct SpecialEnemyState;

struct HazardRenderQueries {
    flecs::query<const TransformComponent, const HitboxComponent, const AsteroidHazard> asteroids;
    flecs::query<const TransformComponent, const MineHazard> mines;
    flecs::query<const TransformComponent, const BlackHoleHazard> blackHoles;
    flecs::query<const TransformComponent, const SpecialEnemyState> specialEnemies;
};

void RegisterHazardMotionRestoreSystem(flecs::world& world);
void RegisterHazardMovementSystem(flecs::world& world);
void RegisterHazardCombatSystem(flecs::world& world);
float GetBlackHolePullRadius(const BlackHoleHazard& hole);
HazardRenderQueries BuildHazardRenderQueries(flecs::world& world);
void DrawHazards(flecs::world& world, const HazardRenderQueries& queries);
// Transient contact sparks draw above hulls so the collision remains visible.
void DrawHazardImpactFeedback(flecs::world& world, const HazardRenderQueries& queries);
// Enemy/environment hazards share damage protection and reward attribution.
void ApplyEnemyHazardDamage(flecs::world& world, flecs::entity target, float damage);
void ResetHazardsForNewRun(flecs::world& world);
void ResetHazardsForNewRun(flecs::world& world, uint64_t seed);

// Frost Rounds: slow an enemy through the same HazardSlowEffect black holes and
// poison use. Re-applying refreshes the duration and keeps the stronger slow.
void ApplyPlayerFrostSlow(flecs::entity target, float seconds, float multiplier);

// Debuffs (movement slow, cooldown slow, poison exposure) never land on a
// dashing ship; Dash start also cleanses whatever it already carries.
bool IsDebuffImmune(flecs::entity target);
void ClearDebuffs(flecs::entity target);
// Movement slow (sonic wave). Same stronger-wins refresh as the frost slow.
void ApplyHazardSlow(flecs::entity target, float seconds, float multiplier);
void ApplyCooldownSlow(flecs::entity target, float seconds, float slowFraction);
void TickCooldownSlow(flecs::entity target, float dt);
// Multiplier for cooldown timers' tick rate: 1 = unaffected.
float CooldownTickScale(flecs::entity target);
flecs::entity SpawnAsteroid(flecs::world& world, float x, float y, float directionRadians, float speed);
int GetAsteroidCap();
flecs::entity SpawnBossMine(flecs::world& world, flecs::entity owner, float x, float y, float directionRadians,
                            float speed);

// Black hole opened by the BlackHole Gun. It pulls only enemies, enemy bullets and
// gems, and its blast hurts enemies: damage * (1 + min(maxBonus, perObjectBonus * objects)).
// Radii and timings come from bullet_effects.json "black_hole".
struct PlayerBlackHoleSpec {
    float damage = 0.f;
    float perObjectBonus = 0.01f;
    float maxBonus = 3.f;
    float sizeScale = 1.f;
};
// Returns an invalid entity when the player-hole cap (4) is reached.
flecs::entity SpawnPlayerBlackHole(flecs::world& world, float x, float y, const PlayerBlackHoleSpec& spec);

// A single mine laid by a regular enemy (Bomber). Capped by hazards.enemy_mine.
flecs::entity SpawnEnemyMine(flecs::world& world, flecs::entity owner, float x, float y);

#ifdef SPACEVIVOR_DEVTOOL
// An ambient black hole, as the hazard timer opens it. Invalid when the ambient cap is reached.
flecs::entity SpawnEnvironmentBlackHole(flecs::world& world, float x, float y);
#endif

// Boss mine ring: concentric rings of sensor mines centred on a point (the
// player), starting just outside the camera. Lengths are unscaled units.
struct BossMineRingSpec {
    int rings = 2;
    float margin = 140.f;        // distance of the first ring beyond the camera half-diagonal
    float ringGap = 380.f;       // distance between rings
    float spacingFactor = 0.92f; // neighbour spacing as a fraction of one sensor diameter
    float sensorRadius = 190.f;
    float lifetime = 25.f;
    float armingSeconds = 0.6f;
};
// Returns the number of mines placed, or 0 when not even one ring fits under the
// boss-mine cap (nothing is placed in that case).
int SpawnBossMineRing(flecs::world& world, flecs::entity owner, float centerX, float centerY,
                      const BossMineRingSpec& spec);
