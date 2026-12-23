#pragma once

#include "data/data_types.hpp"

#include <vector>

float SpawnPhaseMultiplier(const EnvironmentDNAData& dna, float progress);
int ComputeEnemyCap(const ScalingConfig& cfg, int levelIdx);
float ComputeEnemyHpMultiplier(const ScalingConfig& cfg, int levelIdx);
// Regular-enemy HP multiplier blended toward the player's current damage output.
// Equals ComputeEnemyHpMultiplier when the blend is 0 or the DPS is unknown.
float ComputeAdaptiveEnemyHpMultiplier(const ScalingConfig& cfg, int levelIdx, float playerDps);
float ComputeEnemySpeedMultiplier(const ScalingConfig& cfg, int levelIdx);
float ComputeBudgetRate(const ScalingConfig& cfg, int levelIdx);
float ComputeLevelDuration(const ScalingConfig& cfg, int levelIdx);
bool IsBossLevel(const ScalingConfig& cfg, int levelIdx);
float ComputeBossHP(const ScalingConfig& cfg, int threatLevel);
// Runtime boss HP target: average the threat curve with a player-DPS
// target so a boss adapts to the current build without discarding progression.
float ComputeBossHPWithPlayerDps(const ScalingConfig& cfg, int threatLevel, float playerDps);
float ComputeBossScaleT(const ScalingConfig& cfg, int threatLevel);
// Linear 0..1 threat ramp used by abilities whose tuning has explicit low/high
// endpoints instead of the boss HP curve's delayed start level.
float ComputeLinearThreatT(int threatLevel, int startLevel, int endLevel);

// Spawn weight of one archetype at a given threat level:
//   base_weight * weight_decay^(threatLevel - unlockLevel)
// floored at kMinSpawnWeight so a long-unlocked archetype stays reachable at a
// low rate instead of dropping out of the pool.
//
// The result is a float on purpose. Rounding it to an integer and clamping to 1
// collapsed every archetype to the same weight by roughly threat level 25, which
// made the spawn mix uniform and turned weight_decay into dead data for most of
// a run.
extern const float kMinSpawnWeight;
float ComputeSpawnWeight(float baseWeight, float weightDecay, int threatLevel, int unlockLevel);
