#pragma once
#include "flecs.h"
#include "data/data_types.hpp"

void RegisterSpecialEnemyMovementSystem(flecs::world& world);
void RegisterSpecialEnemyCombatSystem(flecs::world& world);
void HandleSpecialEnemyDeath(flecs::entity enemy);
// Suppression: drop any in-progress skill (windup, lunge, parked shot, carried rock).
void SuppressSpecialEnemy(flecs::entity enemy);
void DrawSpecialEnemyHazards(flecs::world& world);
float CarrierLargeRockChance(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float CarrierThrowRange(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float CarrierThrowSpeed(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float CarrierWindup(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float CarrierThrowCooldown(const EnemyMechanicTuning& tuning, int level, int unlockLevel);

float BomberBlastRadius(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float BomberLungeRange(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float BomberLungeSpeed(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float BomberWindup(const EnemyMechanicTuning& tuning, int level, int unlockLevel);

float PoisonTrailLifetime(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float PoisonTrailWidth(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float PoisonCooldownSlowSeconds(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
// Strength ramps min -> max from the archetype's unlock level to scaleEndLevel.
float PoisonCooldownSlow(const EnemyMechanicTuning& tuning, int level, int unlockLevel);

float SonicWaveSpeed(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float SonicWaveHalfAngle(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float SonicWaveSlowSeconds(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float SonicWaveSlow(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
float SonicWaveLifetime(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
// How many sonic shooters may live at once at this level.
int SonicActiveCap(const EnemyMechanicTuning& tuning, int level, int unlockLevel);
int CountActiveSonicShooters(flecs::world& world);
