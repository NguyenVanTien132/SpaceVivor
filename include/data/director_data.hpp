#pragma once

#include <string>

// Spawn director and difficulty scaling (environment_dna.json).

// Spawn director data loaded from environment_dna.json.
// One entry in a threat level's spawn pool.
struct SpawnPoolEntryData {
    std::string id;
    // Weight is a float because it decays geometrically with threat level
    // (base_weight * weight_decay^n). Rounding it to an int collapsed every
    // archetype to the same clamped weight of 1 by roughly threat level 25,
    // which silently turned weight_decay into dead data for most of a run.
    float weight = 1.f;
    int cost = 1;
};

struct ScalingConfig {
    int enemyCapBase = 25;
    int enemyCapAmplitude = 175;
    float enemyCapRate = 0.08f;
    float hpMultAmplitude = 2.0f;
    float hpMultRate = 0.06f;
    float speedMultAmplitude = 0.8f;
    float speedMultRate = 0.05f;
    float speedMultCap = 1.8f;
    float budgetBase = 1.0f;
    float budgetAmplitude = 9.0f;
    float budgetRate = 0.07f;
    float levelDurationBase = 40.0f;
    float levelDurationRate = 0.042727603f;
    float levelDurationFloor = 25.0f;
    int bossInterval = 2;
    float bossBaseHp = 1200.0f;
    float bossHpEndMultiplier = 10.0f;
    float bossDpsTargetSeconds = 10.0f;
    float bossDpsBlend = 0.5f;
    // Optional lower values used at the first boss threat level, blended up to the
    // two fields above by the boss scale curve; negative = same as the late value.
    float bossDpsTargetSecondsStart = -1.f;
    float bossDpsBlendStart = -1.f;
    // Damage cap: a boss loses at most 1 / bossMinKillSeconds of its max HP per second,
    // so no build kills it faster than this many seconds.
    float bossMinKillSeconds = 8.0f;
    // Regular enemies follow the player's damage output the way bosses do, so a
    // heavily upgraded build keeps meeting enemies that live long enough to act.
    // blend 0 = fixed hp_mult curve only. The adaptive multiplier is
    // clamp(seconds * playerDps / refHp, 1, maxMult), faded in between the two levels.
    float enemyHpDpsBlend = 0.f;
    float enemyHpDpsSeconds = 0.05f;
    float enemyHpDpsRefHp = 80.f;
    float enemyHpDpsMaxMult = 40.f;
    int enemyHpDpsStartLevel = 6;
    int enemyHpDpsEndLevel = 24;
    float bossScaleCurveExponent = 1.0f;
    int bossScaleStartLevel = 3;
    int bossScaleEndLevel = 24;
    float budgetCap = 100.f;                     // max budget that can accumulate; prevents burst spawns
    float rangedBulletSpeedBonus = 0.35f;        // extra bullet speed of ranged enemies at bossScaleEndLevel
};

// Global director config and all threat levels loaded from environment_dna.json.
struct EnvironmentDNAData {
    ScalingConfig scaling;
    // Admission uses simulation seconds, with one retained purchase and no catch-up.
    float spawnInterval = 0.18f;
    float pressureSampleSeconds = 0.20f;
    float pressureHigh = 10.f, pressureLow = 5.f;
    float pressureRadiusDiameters = 6.f;
    // Pressure = nearby bodies (a boss counts pressureBossWeight) + enemy bullets in range
    // (pressureProjectileWeight each, capped) + blocked sectors * pressureCoverageWeight.
    float pressureBossWeight = 4.f;
    float pressureProjectileWeight = 0.2f;
    float pressureProjectileCap = 4.f;
    float pressureCoverageWeight = 0.85f;
    float buildSeconds = 22.f, peakSeconds = 3.f, restSeconds = 3.f;
    float bossRecoverySeconds = 5.f;
    float bossAliveBudgetMult =
        1.f; // regular-enemy spawn income multiplier while a boss is alive (<1 = clearer boss fights)
    float spawnReactionSeconds = 0.9f;
    // Annular spawn zone.
    float annularInnerBuffer = 80.f;
    float annularOuterExtra = 300.f;
    float directionalBias = 0.7f;
    // Enemy repositioning.
    float repoDistMult = 5.f; // dist threshold = repoDistMult * camDiag
    int repoCheckInterval = 60;
    // Phase pacing.
    float earlyEndPct = 0.30f;
    float midEndPct = 0.70f;
    float earlyRate = 0.80f;
    float midRate = 1.00f;
    float lateRateStart = 1.20f;
    float lateRateEnd = 1.50f;
    float bossWarningDuration = 2.5f;
    float bossTriggerPct = 0.70f;
};
