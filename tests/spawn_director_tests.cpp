// tests/spawn_director_tests.cpp
// Unit tests for SpawnDirector model functions and threat-level logic.
// These test the pure math/model functions that don't require a live ECS world.

#include "gtest/gtest.h"
#include "core/spawn_director_model.hpp"
#include "data/data_registry.hpp"
#include "data/data_types.hpp"

#include <cmath>

// ============================================================
// SpawnPhaseMultiplier — wave pacing within a level
// ============================================================

static EnvironmentDNAData MakeTestDNA() {
    // Build a minimal DNA with known phase_rates values (flat fields)
    EnvironmentDNAData dna;
    dna.earlyEndPct = 0.3f;
    dna.earlyRate = 0.8f;
    dna.midEndPct = 0.7f;
    dna.midRate = 1.0f;
    dna.lateRateStart = 1.2f;
    dna.lateRateEnd = 1.5f;
    return dna;
}

TEST(SpawnPhaseMultiplier, EarlyPhaseReturnsLowerRate) {
    auto dna = MakeTestDNA();
    float rate = SpawnPhaseMultiplier(dna, 0.1f); // 10% into level = early
    EXPECT_NEAR(rate, dna.earlyRate, 0.01f);
}

TEST(SpawnPhaseMultiplier, MidPhaseReturnsMidRate) {
    auto dna = MakeTestDNA();
    float rate = SpawnPhaseMultiplier(dna, 0.5f); // 50% = mid
    EXPECT_NEAR(rate, dna.midRate, 0.01f);
}

TEST(SpawnPhaseMultiplier, LatePhaseReturnsHigherRate) {
    auto dna = MakeTestDNA();
    float rate = SpawnPhaseMultiplier(dna, 0.9f); // 90% = late
    EXPECT_GE(rate, dna.lateRateStart - 0.01f);
    EXPECT_LE(rate, dna.lateRateEnd + 0.01f);
}

TEST(SpawnPhaseMultiplier, NeverBelowZero) {
    auto dna = MakeTestDNA();
    for (float p = 0.f; p <= 1.f; p += 0.05f) {
        EXPECT_GE(SpawnPhaseMultiplier(dna, p), 0.f);
    }
}

// ============================================================
// Endless scaling formulas — must grow with level index
// ============================================================

TEST(EndlessScaling, EnemyCapIncreasesWithLevel) {
    ScalingConfig cfg;
    int cap0 = ComputeEnemyCap(cfg, 0);
    int cap5 = ComputeEnemyCap(cfg, 5);
    int cap10 = ComputeEnemyCap(cfg, 10);
    EXPECT_GE(cap5, cap0) << "Cap should not decrease at level 5";
    EXPECT_GE(cap10, cap5) << "Cap should not decrease at level 10";
}

TEST(EndlessScaling, EnemyCapHasReasonableUpperBound) {
    // At extreme levels the cap grows, but should be bounded by implementation limit.
    // Verify it doesn't overflow (stays positive and finite).
    ScalingConfig cfg;
    int cap = ComputeEnemyCap(cfg, 1000);
    EXPECT_GT(cap, 0) << "Enemy cap must be positive even at extreme levels";
    EXPECT_LT(cap, 1000000) << "Enemy cap should not overflow to absurd values";
}

TEST(EndlessScaling, HPMultiplierIncreasesWithLevel) {
    ScalingConfig cfg;
    float hp0 = ComputeEnemyHpMultiplier(cfg, 0);
    float hp5 = ComputeEnemyHpMultiplier(cfg, 5);
    float hp20 = ComputeEnemyHpMultiplier(cfg, 20);
    EXPECT_GE(hp5, hp0) << "HP mult should not decrease";
    EXPECT_GE(hp20, hp5) << "HP mult should not decrease";
}

TEST(EndlessScaling, HPMultiplierStartsAtOne) {
    ScalingConfig cfg;
    float hp0 = ComputeEnemyHpMultiplier(cfg, 0);
    EXPECT_NEAR(hp0, 1.f, 0.01f) << "At level 0, HP multiplier should be ~1.0";
}

TEST(EndlessScaling, SpeedMultiplierIncreasesWithLevel) {
    ScalingConfig cfg;
    float sp0 = ComputeEnemySpeedMultiplier(cfg, 0);
    float sp10 = ComputeEnemySpeedMultiplier(cfg, 10);
    EXPECT_GE(sp10, sp0) << "Speed multiplier should not decrease";
}

TEST(EndlessScaling, SpeedMultiplierStartsAtOne) {
    ScalingConfig cfg;
    float sp0 = ComputeEnemySpeedMultiplier(cfg, 0);
    EXPECT_NEAR(sp0, 1.f, 0.01f) << "At level 0, speed multiplier should be ~1.0";
}

TEST(EndlessScaling, BudgetRateIncreasesWithLevel) {
    ScalingConfig cfg;
    float b0 = ComputeBudgetRate(cfg, 0);
    float b5 = ComputeBudgetRate(cfg, 5);
    EXPECT_GE(b5, b0) << "Budget rate should not decrease with higher levels";
    EXPECT_GT(b0, 0.f) << "Budget rate must be positive";
}

// ============================================================
// Data Registry integration — enemy data loads correctly
// ============================================================

TEST(SpawnDirectorData, EnemyRegistryHasAllArchetypes) {
    DataRegistry dr;
    dr.loadAll("data/");

    const char* expectedIds[] = {"mimic", "beta", "hollow", "gamma", "boss"};
    for (const char* id : expectedIds) {
        const auto& e = dr.getEnemy(id);
        EXPECT_EQ(e.id, std::string(id)) << "Enemy '" << id << "' should be in the registry";
        if (std::string(id) != "boss") {
            EXPECT_TRUE(e.hp > 0.f) << id << " HP should be > 0";
            EXPECT_TRUE(e.speed > 0.f) << id << " speed should be > 0";
            EXPECT_TRUE(e.size > 0.f) << id << " size should be > 0";
        }
    }
}

TEST(SpawnDirectorData, ScalingConfigLoadedCorrectly) {
    DataRegistry dr;
    dr.loadAll("data/");
    const auto& dna = dr.getEnvironmentDNA();
    EXPECT_GT(dna.scaling.enemyCapBase, 0);
    EXPECT_GT(dna.scaling.levelDurationBase, 0.f);
    EXPECT_NEAR(dna.scaling.levelDurationBase, 40.f, 0.001f);
    EXPECT_NEAR(dna.scaling.levelDurationFloor, 25.f, 0.001f);
    EXPECT_NEAR(dna.bossTriggerPct, 0.70f, 0.001f);
    EXPECT_NEAR(dna.scaling.bossBaseHp, 3200.f, 0.001f);
    EXPECT_NEAR(dna.scaling.bossHpEndMultiplier, 15.f, 0.001f);
    EXPECT_EQ(dna.scaling.enemyCapAmplitude, 1404);
    EXPECT_NEAR(dna.scaling.budgetBase, 9.36f, 0.001f);
    EXPECT_NEAR(dna.scaling.budgetAmplitude, 21.528f, 0.001f);
    EXPECT_NEAR(dna.scaling.budgetRate, 0.10f, 0.001f);
}

TEST(SpawnDirectorData, ArcadeGroupsResolveSizesAndKeepDistinctBehaviors) {
    DataRegistry dr;
    dr.loadAll("data/");
    ASSERT_TRUE(dr.isLoaded());
    const auto& p = dr.getPlayer();
    EXPECT_FLOAT_EQ(p.visualSize, 24.f);
    EXPECT_NEAR(p.hitboxRadius, 15.6f, .001f);
    EXPECT_FLOAT_EQ(p.speed, 360.f);
    EXPECT_FLOAT_EQ(p.dashSpeed, 660.f);
    const auto& m = dr.getEnemy("mimic");
    const auto& h = dr.getEnemy("hollow");
    const auto& g = dr.getEnemy("gamma");
    EXPECT_FLOAT_EQ(m.size, h.size);
    EXPECT_FLOAT_EQ(m.speed, h.speed);
    EXPECT_NEAR(m.hitboxRadius, m.size * .65f, .001f);
    EXPECT_EQ(m.movementType, "direct_seek");
    EXPECT_EQ(h.movementType, "state_machine");
    EXPECT_GT(h.dashSpeed, h.speed);
    EXPECT_EQ(g.movementType, "offset_flanking");
    EXPECT_GT(g.size, m.size);
    EXPECT_GT(g.fireCooldown, 0);
    EXPECT_NEAR(g.attackRange, 300.f, .001f);
    EXPECT_NEAR(g.fireBulletRadius, 7.20f, .001f);
    EXPECT_NEAR(g.fireBulletSpeed, 331.5f, .001f);
    const auto& boss = dr.getEnemy("boss");
    EXPECT_GT(boss.hardSize, boss.easySize);
    EXPECT_GT(boss.easySize, g.size);
    EXPECT_NEAR(boss.collisionRatio, .65f, .001f);
}

TEST(EndlessScaling, LinearThreatRampUsesConfiguredEndpoints) {
    EXPECT_FLOAT_EQ(ComputeLinearThreatT(1, 1, 24), 0.f);
    EXPECT_NEAR(ComputeLinearThreatT(12, 1, 24), 11.f / 23.f, 0.001f);
    EXPECT_FLOAT_EQ(ComputeLinearThreatT(24, 1, 24), 1.f);
    EXPECT_FLOAT_EQ(ComputeLinearThreatT(30, 1, 24), 1.f);
}

TEST(EndlessScaling, BossHpRampsFromEarlyToLateTarget) {
    ScalingConfig cfg;
    cfg.bossBaseHp = 1350.f;
    cfg.bossHpEndMultiplier = 10.f;
    cfg.bossScaleStartLevel = 3;
    cfg.bossScaleEndLevel = 24;

    EXPECT_NEAR(ComputeBossHP(cfg, 2), 1350.f, 0.001f);
    EXPECT_GT(ComputeBossHP(cfg, 12), ComputeBossHP(cfg, 2));
    EXPECT_NEAR(ComputeBossHP(cfg, 24), 13500.f, 0.001f);
}

TEST(EndlessScaling, BossHpAveragesLegacyCurveWithPlayerDpsTarget) {
    ScalingConfig cfg;
    cfg.bossBaseHp = 1000.f;
    cfg.bossHpEndMultiplier = 10.f;
    cfg.bossScaleStartLevel = 3;
    cfg.bossScaleEndLevel = 24;

    const float legacyHp = ComputeBossHP(cfg, 12);
    const float playerDps = 200.f;
    const float expected = (legacyHp + 10.f * playerDps) * 0.5f;
    EXPECT_NEAR(ComputeBossHPWithPlayerDps(cfg, 12, playerDps), expected, 0.001f);
}

TEST(EndlessScaling, BossHpUsesConfiguredDpsTargetAndBlend) {
    ScalingConfig cfg;
    cfg.bossBaseHp = 1000.f;
    cfg.bossHpEndMultiplier = 1.f;
    cfg.bossDpsTargetSeconds = 20.f;
    cfg.bossDpsBlend = 0.25f;

    EXPECT_NEAR(ComputeBossHPWithPlayerDps(cfg, 12, 200.f), 1750.f, 0.001f);
}

TEST(EndlessScaling, BossDpsFollowRampsFromStartToLateValues) {
    ScalingConfig cfg;
    cfg.bossBaseHp = 1000.f;
    cfg.bossHpEndMultiplier = 1.f;
    cfg.bossScaleStartLevel = 3;
    cfg.bossScaleEndLevel = 23;
    cfg.bossDpsTargetSecondsStart = 10.f;
    cfg.bossDpsBlendStart = 0.2f;
    cfg.bossDpsTargetSeconds = 20.f;
    cfg.bossDpsBlend = 0.6f;

    // legacy HP 1000, player DPS 100: DPS term is target * 100.
    EXPECT_NEAR(ComputeBossHPWithPlayerDps(cfg, 3, 100.f), 1000.f * 0.8f + 1000.f * 0.2f, 0.001f);
    EXPECT_NEAR(ComputeBossHPWithPlayerDps(cfg, 23, 100.f), 1000.f * 0.4f + 2000.f * 0.6f, 0.001f);
    EXPECT_NEAR(ComputeBossHPWithPlayerDps(cfg, 13, 100.f), 1000.f * 0.6f + 1500.f * 0.4f, 0.001f);
}

TEST(EndlessScaling, BossScaleCurveExponentDelaysEarlyRamp) {
    ScalingConfig cfg;
    cfg.bossBaseHp = 1000.f;
    cfg.bossHpEndMultiplier = 10.f;
    cfg.bossScaleStartLevel = 3;
    cfg.bossScaleEndLevel = 24;
    cfg.bossScaleCurveExponent = 2.f;

    EXPECT_NEAR(ComputeBossScaleT(cfg, 3), 0.f, 0.001f);
    EXPECT_NEAR(ComputeBossScaleT(cfg, 24), 1.f, 0.001f);
    EXPECT_LT(ComputeBossScaleT(cfg, 12), 12.f / 21.f);
    EXPECT_LT(ComputeBossHP(cfg, 12), 1000.f * (1.f + (12.f / 21.f) * 9.f));
}

TEST(SpawnDirectorData, BossIntervalIsValid) {
    DataRegistry dr;
    dr.loadAll("data/");
    const auto& dna = dr.getEnvironmentDNA();
    EXPECT_GT(dna.scaling.bossInterval, 0);
    EXPECT_EQ(dna.scaling.bossInterval, 2);
    EXPECT_TRUE(IsBossLevel(dna.scaling, dna.scaling.bossInterval - 1));
    EXPECT_FLOAT_EQ(dna.scaling.bossDpsTargetSeconds, 18.f);
    EXPECT_FLOAT_EQ(dna.scaling.bossDpsBlend, 0.55f);
}

TEST(EndlessScaling, LevelDurationUsesHordeCadenceFloor) {
    ScalingConfig cfg;
    cfg.levelDurationBase = 40.f;
    cfg.levelDurationRate = 0.042727603f;
    cfg.levelDurationFloor = 25.f;
    EXPECT_NEAR(ComputeLevelDuration(cfg, 0), 40.f, 0.001f);
    EXPECT_NEAR(ComputeLevelDuration(cfg, 11), 25.f, 0.001f);
    EXPECT_NEAR(ComputeLevelDuration(cfg, 50), 25.f, 0.001f);
}

// ============================================================
// ComputeSpawnWeight — archetype mix across threat levels
//
// Weights stay fractional. Rounding to an int with std::max(1, ...) would clamp every
// geometrically decaying archetype to exactly 1 by about threat level 25, making the
// spawn mix uniform and weight_decay ineffective for most of a run.
// ============================================================

TEST(ComputeSpawnWeight, DecaysAsThreatLevelRises) {
    // base 10, decay 0.85, unlocked at level 1
    const float atUnlock = ComputeSpawnWeight(10.f, 0.85f, 1, 1);
    const float later = ComputeSpawnWeight(10.f, 0.85f, 10, 1);
    const float muchLater = ComputeSpawnWeight(10.f, 0.85f, 25, 1);

    EXPECT_FLOAT_EQ(atUnlock, 10.f); // decay^0 == 1
    EXPECT_LT(later, atUnlock);
    EXPECT_LT(muchLater, later);
}

TEST(ComputeSpawnWeight, StaysAboveFloorAndNeverZero) {
    // Far past unlock, the raw value underflows toward zero; the floor keeps the
    // archetype reachable rather than silently dropping it from the pool.
    const float w = ComputeSpawnWeight(2.f, 0.95f, 500, 1);
    EXPECT_GE(w, kMinSpawnWeight);
    EXPECT_GT(w, 0.f);
}

TEST(ComputeSpawnWeight, DistinctArchetypesStayDistinctLateGame) {
    // The exact failure mode of the old integer clamp: at threat level 30 the
    // rounded weights were all 1, making these equal.
    const float mimic = ComputeSpawnWeight(10.f, 0.85f, 30, 1);
    const float gamma = ComputeSpawnWeight(2.f, 0.95f, 30, 4);

    EXPECT_NE(mimic, gamma);
    // Slower decay eventually overtakes a larger base weight — this ordering is
    // the whole point of weight_decay and was lost entirely under the clamp.
    EXPECT_GT(gamma, mimic);
}

// Presentation moved out of C++ if-chains into enemies.json. Without these the
// omission is invisible: a missing field just yields the grey default tint and a
// Mimic sprite, which is easy to miss on a fast-moving enemy.
TEST(SpawnDirectorData, EveryArchetypeDeclaresItsColourAndSprite) {
    DataRegistry dr;
    dr.loadAll("data/");

    for (const auto& pair : dr.getAllEnemies()) {
        const EnemyData& e = pair.second;
        EXPECT_FALSE(e.sprite.empty()) << e.id << " has no sprite field";
        EXPECT_GT(e.colorA, 0) << e.id << " is fully transparent";
        // The struct default is the grey 200,200,200 fallback; a real archetype
        // is expected to override it.
        const bool isDefaultGrey = (e.colorR == 200 && e.colorG == 200 && e.colorB == 200);
        EXPECT_FALSE(isDefaultGrey) << e.id << " left the fallback grey tint";
    }
}

TEST(SpawnDirectorData, VisualAndCollisionSizesAreIndependent) {
    DataRegistry dr;
    dr.loadAll("data/");

    const auto& player = dr.getPlayer();
    EXPECT_GT(player.visualSize, 0.f);
    EXPECT_GT(player.hitboxRadius, 0.f);
    EXPECT_GT(player.pickupCollectionRadius, player.hitboxRadius);
    EXPECT_GT(player.gemCollectionRadius, player.pickupCollectionRadius);
    EXPECT_NEAR(player.levelXpBase, 50.f, 0.001f);
    EXPECT_NEAR(player.levelXpExponent, 1.25f, 0.001f);

    const auto& mimic = dr.getEnemy("mimic");
    EXPECT_GT(mimic.size, mimic.hitboxRadius);
}

TEST(SpawnDirectorData, ArchetypeColoursAreDistinguishable) {
    DataRegistry dr;
    dr.loadAll("data/");

    std::vector<std::pair<std::string, uint32_t>> packed;
    for (const auto& pair : dr.getAllEnemies()) {
        const EnemyData& e = pair.second;
        packed.emplace_back(e.id, (uint32_t(e.colorR) << 16) | (uint32_t(e.colorG) << 8) | uint32_t(e.colorB));
    }
    ASSERT_GE(packed.size(), 2u);

    for (std::size_t i = 0; i < packed.size(); ++i)
        for (std::size_t j = i + 1; j < packed.size(); ++j)
            EXPECT_NE(packed[i].second, packed[j].second)
                << packed[i].first << " and " << packed[j].first << " share a tint; the player cannot tell them apart";
}

TEST(SpawnDirectorData, ShippedEnemyWeightsRemainDistinctLateGame) {
    DataRegistry dr;
    dr.loadAll("data/");

    // Use the real enemies.json rather than hardcoded numbers, so retuning the
    // data cannot silently invalidate this guard.
    std::vector<float> weights;
    for (const auto& pair : dr.getAllEnemies()) {
        const EnemyData& e = pair.second;
        if (e.id == "boss" || e.baseWeight <= 0.f)
            continue;
        weights.push_back(ComputeSpawnWeight(e.baseWeight, e.weightDecay, 30, e.unlockLevel));
    }
    ASSERT_GE(weights.size(), 2u) << "expected at least two non-boss archetypes";

    // No two archetypes may collapse onto the same weight at threat level 30.
    for (std::size_t i = 0; i < weights.size(); ++i) {
        EXPECT_GT(weights[i], 0.f);
        for (std::size_t j = i + 1; j < weights.size(); ++j) {
            EXPECT_NE(weights[i], weights[j])
                << "archetype weights collapsed at threat level 30 (index " << i << " vs " << j << ")";
        }
    }
}

TEST(ComputeSpawnWeight, ZeroWeightDisablesSelection) {
    EXPECT_FLOAT_EQ(ComputeSpawnWeight(0.f, .9f, 100, 1), 0.f);
    EXPECT_FLOAT_EQ(ComputeSpawnWeight(-1.f, .9f, 100, 1), 0.f);
}
TEST(SpawnDirectorData, PricesAlwaysFitUnscaledCapacity) {
    DataRegistry registry;
    registry.loadAll("data/");
    ASSERT_TRUE(registry.isLoaded());
    EXPECT_FLOAT_EQ(registry.getEnvironmentDNA().scaling.budgetCap, 30.f);
    for (const auto& [id, enemy] : registry.getAllEnemies()) {
        if (id == "boss" || id == "collector")
            continue;
        EXPECT_LE(enemy.spawnCost, registry.getEnvironmentDNA().scaling.budgetCap);
    }
}

TEST(AdaptiveEnemyHp, BlendOfZeroKeepsTheFixedCurve) {
    ScalingConfig cfg;
    cfg.enemyHpDpsBlend = 0.f;
    for (int level : {0, 5, 12, 40})
        EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, level, 50000.f), ComputeEnemyHpMultiplier(cfg, level));
}

TEST(AdaptiveEnemyHp, UnknownPlayerDpsKeepsTheFixedCurve) {
    ScalingConfig cfg;
    cfg.enemyHpDpsBlend = 0.5f;
    EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, 20, 0.f), ComputeEnemyHpMultiplier(cfg, 20));
    EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, 20, -5.f), ComputeEnemyHpMultiplier(cfg, 20));
}

TEST(AdaptiveEnemyHp, FadesInBetweenStartAndEndLevel) {
    ScalingConfig cfg;
    cfg.enemyHpDpsBlend = 0.5f;
    cfg.enemyHpDpsStartLevel = 6;
    cfg.enemyHpDpsEndLevel = 26;
    cfg.enemyHpDpsSeconds = 0.05f;
    cfg.enemyHpDpsRefHp = 80.f;
    cfg.enemyHpDpsMaxMult = 40.f;
    const float dps = 16000.f; // adaptive multiplier 10
    // Threat level 6 (index 5): ramp is still zero.
    EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, 5, dps), ComputeEnemyHpMultiplier(cfg, 5));
    // Threat level 26 (index 25): full blend.
    const float legacy = ComputeEnemyHpMultiplier(cfg, 25);
    EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, 25, dps), legacy * 0.5f + 10.f * 0.5f);
    // Halfway: the blend is halved.
    const float mid = ComputeEnemyHpMultiplier(cfg, 15);
    EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, 15, dps), mid * 0.75f + 10.f * 0.25f);
}

TEST(AdaptiveEnemyHp, AdaptiveTermIsClamped) {
    ScalingConfig cfg;
    cfg.enemyHpDpsBlend = 1.f;
    cfg.enemyHpDpsStartLevel = 1;
    cfg.enemyHpDpsEndLevel = 2;
    cfg.enemyHpDpsMaxMult = 40.f;
    EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, 30, 1.0e9f), 40.f);
    EXPECT_FLOAT_EQ(ComputeAdaptiveEnemyHpMultiplier(cfg, 30, 1.f), 1.f);
}
