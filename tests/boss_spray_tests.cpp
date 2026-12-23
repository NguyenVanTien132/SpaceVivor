#include "gtest/gtest.h"
#include "components/boss_abilities.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/hazards.hpp"
#include "components/input.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "render/camera_state.hpp"
#include "systems/boss_ability_system.hpp"
#include "systems/devtool_state.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "systems/enemy_ai_system.hpp"
#include "systems/screen_noise.hpp"
#include "systems/hazard_system.hpp"
#include "systems/player_movement_system.hpp"
#include "systems/upgrade_bonuses.hpp"

#include <cmath>
#include <vector>

namespace {
constexpr float kDeg = 3.14159265f / 180.f;

struct BulletInfo {
    float vx, vy;
    SprayBulletData data;
};
} // namespace

class BossSprayTest : public ::testing::Test {
protected:
    flecs::world world;
    flecs::entity player;

    void SetUp() override {
        gDataRegistry.loadAll("data/");
        gDevToolPlayerInvincible = false;
        ResetUpgradeBonuses();
        gCameraState.initialized = false;
        PhaseMovement = world.entity().add(flecs::Phase).depends_on(flecs::OnUpdate);
        PhaseCollision = world.entity().add(flecs::Phase).depends_on(PhaseMovement);
        PhaseCombat = world.entity().add(flecs::Phase).depends_on(PhaseCollision);
        gPoolManager.init(world);
        world.set<PoolManagerRef>({&gPoolManager});
        ResetBossAbilitySystemState(7);
        RegisterBossAbilitySystem(world);
        placePlayer(1000.f, 0.f);
    }
    void TearDown() override { gCameraState.initialized = false; }

    void placePlayer(float x, float y) {
        if (player.is_valid())
            player.destruct();
        player = world.entity()
                     .add<ActiveTag>()
                     .add<PlayerTag>()
                     .set<TransformComponent>({x, y})
                     .set<VelocityComponent>({})
                     .set<HitboxComponent>({15.6f})
                     .set<HPComponent>({300, 300})
                     .set<MagnetState>({})
                     .set<DashState>({});
    }

    // A boss at the origin that carries only the Spray skill and fires on the next tick.
    flecs::entity sprayBoss(int threatLevel) {
        BossAbilitySet bas;
        bas.threatLevel = threatLevel;
        bas.hasSpray = true;
        bas.hasCharge = false;
        bas.hasSummon = false;
        bas.hasMineRing = false;
        bas.bulletSprayCooldown = 0.f;
        bas.castGap = 0.f;
        bas.castGapLimit = 0.f;
        bas.sprayCount = gDataRegistry.getBossAbilities().bulletSprayCount;
        bas.sprayDamage = gDataRegistry.getBossAbilities().bulletSprayDamage;
        return world.entity()
            .add<ActiveTag>()
            .add<EnemyTag>()
            .add<BossTag>()
            .set<TransformComponent>({0, 0})
            .set<HitboxComponent>({40.f})
            .set<HPComponent>({1000, 1000})
            .set<BossAbilitySet>(bas);
    }

    std::vector<BulletInfo> bullets() {
        std::vector<BulletInfo> out;
        world.query_builder<const VelocityComponent, const SprayBulletData>()
            .with<EnemyBulletTag>()
            .with<ActiveTag>()
            .build()
            .each([&](const VelocityComponent& v, const SprayBulletData& d) { out.push_back({v.vx, v.vy, d}); });
        return out;
    }
};

TEST_F(BossSprayTest, FanIsAimedAtThePlayerAndAllBulletsStayInsideTheArc) {
    sprayBoss(1);
    world.progress(1.f / 60.f);
    const auto shots = bullets();
    ASSERT_EQ(static_cast<int>(shots.size()), gDataRegistry.getBossAbilities().bulletSprayCount);
    const float halfArc = gDataRegistry.getBossAbilities().bulletSprayFanDegrees * 0.5f + 0.01f;
    for (const BulletInfo& b : shots) {
        EXPECT_GT(b.vx, 0.f); // player is on +x
        EXPECT_LE(std::fabs(std::atan2(b.vy, b.vx)) / kDeg, halfArc);
        EXPECT_EQ(b.data.kind, SprayBulletKind::Normal); // specials are not unlocked at threat 1
        EXPECT_FLOAT_EQ(b.data.damage, gDataRegistry.getBossAbilities().bulletSprayDamage);
    }
}

TEST_F(BossSprayTest, SprayDamageDoesNotScaleWithThreatLevel) {
    auto low = world.entity().add<ActiveTag>().set<TransformComponent>({0, 0});
    auto high = world.entity().add<ActiveTag>().set<TransformComponent>({0, 0});
    AssignBossAbilities(low, 1);
    AssignBossAbilities(high, 30);
    EXPECT_FLOAT_EQ(low.get<BossAbilitySet>().sprayDamage, high.get<BossAbilitySet>().sprayDamage);
    EXPECT_FLOAT_EQ(low.get<BossAbilitySet>().sprayDamage, gDataRegistry.getBossAbilities().bulletSprayDamage);
}

TEST_F(BossSprayTest, SlowBulletSlowsCooldownsOnHitAndDashBlocksIt) {
    const auto& cfg = gDataRegistry.getBossAbilities();
    SpawnEnemyBullet(1000, 0, 1, 0, 1.f, 8.f, 2.f, 40.f, kBulletVariantSlow, SprayBulletKind::Slow);
    world.progress(1.f / 60.f);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 260.f);
    ASSERT_TRUE(player.has<CooldownSlowEffect>());
    EXPECT_FLOAT_EQ(player.get<CooldownSlowEffect>().slowFraction, cfg.slowBulletFraction);
    EXPECT_FLOAT_EQ(player.get<CooldownSlowEffect>().remainingSeconds, cfg.slowBulletSeconds);

    // A second hit refreshes, never stacks.
    SpawnEnemyBullet(1000, 0, 1, 0, 1.f, 8.f, 2.f, 40.f, kBulletVariantSlow, SprayBulletKind::Slow);
    world.progress(1.f / 60.f);
    EXPECT_FLOAT_EQ(player.get<CooldownSlowEffect>().slowFraction, cfg.slowBulletFraction);

    player.remove<CooldownSlowEffect>();
    player.get_mut<DashState>().iframeActive = true;
    const float hp = player.get<HPComponent>().current;
    SpawnEnemyBullet(1000, 0, 1, 0, 1.f, 8.f, 2.f, 40.f, kBulletVariantSlow, SprayBulletKind::Slow);
    world.progress(1.f / 60.f);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, hp);
    EXPECT_FALSE(player.has<CooldownSlowEffect>());
}

TEST_F(BossSprayTest, SplitBulletBreaksIntoTwoHalfDamageChildrenAtEndOfLife) {
    placePlayer(0, 900);
    SpawnEnemyBullet(0, 0, 1, 0, 250.f, 8.f, 0.001f, 40.f, kBulletVariantSplit, SprayBulletKind::Split);
    world.progress(1.f / 60.f);
    const auto shots = bullets();
    ASSERT_EQ(shots.size(), 2u);
    for (const BulletInfo& b : shots) {
        EXPECT_TRUE(b.data.child);
        EXPECT_EQ(b.data.kind, SprayBulletKind::Normal);
        EXPECT_FLOAT_EQ(b.data.damage, 20.f);
        EXPECT_GT(b.vx, 0.f); // end of life: children keep going forward
    }
    EXPECT_LT(shots[0].vy * shots[1].vy, 0.f); // one each side
}

TEST_F(BossSprayTest, SplitBulletDoesNotSplitOnThePlayer) {
    SpawnEnemyBullet(1000, 0, 1, 0, 1.f, 8.f, 2.f, 40.f, kBulletVariantSplit, SprayBulletKind::Split);
    world.progress(1.f / 60.f);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 260.f);
    EXPECT_TRUE(bullets().empty());
}

TEST_F(BossSprayTest, SplitBulletDoesNotSplitOnTheScreenEdge) {
    placePlayer(0, 900);
    gCameraState.initialized = true;
    gCameraState.camera.target = {0.f, 0.f};
    gCameraState.camera.zoom = 1.f;
    gCameraState.baseWidth = 100;
    gCameraState.baseHeight = 100;
    SpawnEnemyBullet(200, 0, 1, 0, 250.f, 8.f, 5.f, 40.f, kBulletVariantSplit, SprayBulletKind::Split);
    world.progress(1.f / 60.f);
    const auto shots = bullets();
    ASSERT_EQ(shots.size(), 1u);
    EXPECT_FALSE(shots[0].data.child);
    EXPECT_EQ(shots[0].data.kind, SprayBulletKind::Split);
}

TEST_F(BossSprayTest, EnemyBulletsPassThroughAsteroids) {
    placePlayer(0, 900);
    world.entity()
        .add<ActiveTag>()
        .set<TransformComponent>({0, 0})
        .set<HitboxComponent>({60.f})
        .set<AsteroidHazard>({});
    SpawnEnemyBullet(0, 0, 1, 0, 1.f, 8.f, 2.f, 40.f, kBulletVariantSpray, SprayBulletKind::Normal);
    SpawnEnemyBullet(0, 0, 1, 0, 1.f, 8.f, 2.f, 40.f, kBulletVariantSplit, SprayBulletKind::Split);
    world.progress(1.f / 60.f);
    EXPECT_EQ(bullets().size(), 2u);
}

TEST_F(BossSprayTest, AcceleratingBulletEasesFromLaunchSpeedUpToCruisingSpeed) {
    placePlayer(0, 900);
    const auto& cfg = gDataRegistry.getBossAbilities();
    SpawnEnemyBullet(0, 0, 1, 0, 250.f, 8.f, 10.f, 40.f, kBulletVariantAccel, SprayBulletKind::Accel);
    auto speedNow = [&] {
        const auto shots = bullets();
        return shots.empty() ? -1.f : std::hypot(shots[0].vx, shots[0].vy);
    };
    EXPECT_NEAR(speedNow(), 250.f * cfg.accelStartSpeedMult, 1e-3f);
    world.progress(cfg.accelSeconds * 0.5f);
    const float mid = speedNow();
    EXPECT_GT(mid, 250.f * cfg.accelStartSpeedMult);
    EXPECT_LT(mid, 250.f * cfg.accelEndSpeedMult);
    world.progress(cfg.accelSeconds);
    EXPECT_NEAR(speedNow(), 250.f * cfg.accelEndSpeedMult, 1e-2f);
}

TEST(BossSprayMath, SplitChildDirectionIsUnitLengthAndSymmetric) {
    float ax, ay, bx, by;
    SplitChildDirection(-1.f, 0.f, 0.7f, 1.f, ax, ay);
    SplitChildDirection(-1.f, 0.f, 0.7f, -1.f, bx, by);
    EXPECT_NEAR(std::hypot(ax, ay), 1.f, 1e-5f);
    EXPECT_NEAR(std::hypot(bx, by), 1.f, 1e-5f);
    EXPECT_LT(ax, 0.f);
    EXPECT_NEAR(ax, bx, 1e-5f);
    EXPECT_NEAR(ay, -by, 1e-5f);
    EXPECT_GT(std::fabs(ay), 0.f);
}

TEST(BossSprayMath, SpecialBulletChancesRampFromUnlockToTheEndOfScaling) {
    gDataRegistry.loadAll("data/");
    const auto& cfg = gDataRegistry.getBossAbilities();
    const int end = cfg.scalingThreatLevelEnd;
    auto slow = [&](int tl) {
        return SprayKindChance(tl, cfg.unlockSlowBullet, cfg.slowBulletChance, cfg.slowBulletChanceMax, cfg);
    };
    EXPECT_EQ(cfg.unlockSlowBullet, 6);
    EXPECT_FLOAT_EQ(slow(cfg.unlockSlowBullet - 1), 0.f);
    EXPECT_FLOAT_EQ(slow(cfg.unlockSlowBullet), 0.2f);
    EXPECT_FLOAT_EQ(slow(end), 0.4f);
    EXPECT_FLOAT_EQ(slow(end + 20), 0.4f);
    EXPECT_EQ(cfg.unlockSplitBullet, 10);
    EXPECT_FLOAT_EQ(SprayKindChance(10, cfg.unlockSplitBullet, cfg.splitBulletChance, cfg.splitBulletChanceMax, cfg),
                    0.1f);
    EXPECT_FLOAT_EQ(SprayKindChance(end, cfg.unlockSplitBullet, cfg.splitBulletChance, cfg.splitBulletChanceMax, cfg),
                    0.2f);
    EXPECT_EQ(cfg.unlockAccelBullet, 10);
    EXPECT_FLOAT_EQ(SprayKindChance(end, cfg.unlockAccelBullet, cfg.accelBulletChance, cfg.accelBulletChanceMax, cfg),
                    0.2f);
}

class BossMineRingTest : public ::testing::Test {
protected:
    flecs::world world;
    flecs::entity boss;
    void SetUp() override {
        gDataRegistry.loadAll("data/");
        gDevToolPlayerInvincible = false;
        ResetUpgradeBonuses();
        gCameraState.initialized = false;
        PhaseMovement = world.entity().add(flecs::Phase).depends_on(flecs::OnUpdate);
        PhaseCollision = world.entity().add(flecs::Phase).depends_on(PhaseMovement);
        PhaseCombat = world.entity().add(flecs::Phase).depends_on(PhaseCollision);
        gPoolManager.init(world);
        world.set<PoolManagerRef>({&gPoolManager});
        ResetBossAbilitySystemState(7);
        RegisterBossAbilitySystem(world);
        ResetHazardsForNewRun(world, 12345);
        world.entity()
            .add<ActiveTag>()
            .add<PlayerTag>()
            .set<TransformComponent>({1000, 0})
            .set<VelocityComponent>({})
            .set<HitboxComponent>({15.6f})
            .set<HPComponent>({300, 300})
            .set<MagnetState>({})
            .set<DashState>({});
        BossAbilitySet bas;
        bas.threatLevel = 20;
        bas.hasSpray = bas.hasCharge = bas.hasSummon = false;
        bas.hasMineRing = true;
        bas.castGap = bas.castGapLimit = 0.f;
        boss = world.entity()
                   .add<ActiveTag>()
                   .add<EnemyTag>()
                   .add<BossTag>()
                   .set<TransformComponent>({0, 0})
                   .set<HitboxComponent>({40.f})
                   .set<HPComponent>({1000, 1000})
                   .set<BossAbilitySet>(bas);
        world.progress(.001f); // public hazard spawns need an active simulation delta
    }
    int mines(HazardOwner owner) {
        int n = 0;
        world.query_builder<const MineHazard>().with<ActiveTag>().build().each([&](const MineHazard& m) {
            if (m.owner == owner)
                ++n;
        });
        return n;
    }
};

TEST_F(BossMineRingTest, RingIsCastOnceWhenTheBossFallsToTheThresholdAndNeverAgain) {
    const auto& cfg = gDataRegistry.getBossAbilities();
    world.progress(1.f / 60.f);
    EXPECT_EQ(mines(HazardOwner::Boss), 0); // full health: nothing

    boss.get_mut<HPComponent>().current = 1000.f * cfg.mineRingTriggerHpFraction + 1.f; // just above
    world.progress(1.f / 60.f);
    EXPECT_EQ(mines(HazardOwner::Boss), 0);

    boss.get_mut<HPComponent>().current = 1000.f * cfg.mineRingTriggerHpFraction;
    world.progress(1.f / 60.f);
    const int laid = mines(HazardOwner::Boss);
    EXPECT_GT(laid, 0);
    EXPECT_LE(laid, gDataRegistry.getHazards().bossMineMaxCount);
    EXPECT_TRUE(boss.get<BossAbilitySet>().mineRingDone);

    boss.get_mut<HPComponent>().current = 100.f;
    for (int i = 0; i < 30; ++i)
        world.progress(1.f / 60.f);
    EXPECT_EQ(mines(HazardOwner::Boss), laid); // once only, even much lower
    EXPECT_EQ(mines(HazardOwner::Enemy), 0);   // the Bomber's mines are counted separately
}

TEST(BossSprayMath, MineRingKeepsItsSizeAndPacksTighterWithThreat) {
    gDataRegistry.loadAll("data/");
    const auto& cfg = gDataRegistry.getBossAbilities();
    const BossMineRingSpec early = BuildMineRingSpec(1, cfg);
    const BossMineRingSpec late = BuildMineRingSpec(cfg.scalingThreatLevelEnd, cfg);
    EXPECT_EQ(early.rings, 2);
    EXPECT_EQ(late.rings, 2);
    EXPECT_FLOAT_EQ(early.margin, late.margin);
    EXPECT_FLOAT_EQ(early.ringGap, late.ringGap);
    EXPECT_FLOAT_EQ(early.spacingFactor, cfg.mineRingSpacingFactor);
    EXPECT_FLOAT_EQ(late.spacingFactor, cfg.mineRingSpacingFactorMin);
    EXPECT_LT(late.spacingFactor, early.spacingFactor);
    EXPECT_FLOAT_EQ(early.sensorRadius, late.sensorRadius);
    EXPECT_FLOAT_EQ(early.lifetime, late.lifetime);
    EXPECT_FLOAT_EQ(early.armingSeconds, late.armingSeconds);
}

TEST(BossTuning, DamageCapTurnRateAndMineCapMatchTheDesign) {
    gDataRegistry.loadAll("data/");
    EXPECT_FLOAT_EQ(gDataRegistry.getEnvironmentDNA().scaling.bossMinKillSeconds, 8.f);
    EXPECT_NEAR(BossDamageCapState{}.maxDmgFractionPerSecond, 1.f / 8.f, 1e-6f);
    EXPECT_FLOAT_EQ(gDataRegistry.getEnemy("boss").turnRate, 0.45f);
    EXPECT_EQ(gDataRegistry.getHazards().bossMineMaxCount, 128);
    EXPECT_LE(gDataRegistry.getHazards().enemyMineMaxCount, 16); // Bomber mines keep their old ceiling
    EXPECT_GE(POOL_SIZE_MINE,
              10 + gDataRegistry.getHazards().bossMineMaxCount + gDataRegistry.getHazards().enemyMineMaxCount);
}

class DashCooldownSlowTest : public ::testing::Test {
protected:
    flecs::world world;
    void SetUp() override {
        gDataRegistry.loadAll("data/");
        ResetUpgradeBonuses();
        PhaseMovement = world.entity().add(flecs::Phase).depends_on(flecs::OnUpdate);
        RegisterPlayerMovementSystem(world);
    }
};

TEST_F(DashCooldownSlowTest, DashRechargesSlowerWhileCooldownSlowIsActive) {
    auto make = [&](bool slowed) {
        DashState dash;
        dash.cooldownTimer = 1.f;
        auto e = world.entity()
                     .add<PlayerTag>()
                     .add<ActiveTag>()
                     .set<VelocityComponent>({})
                     .set<PlayerStats>({})
                     .set<DashState>(dash)
                     .set<InputComponent>({})
                     .set<GameStats>({});
        if (slowed)
            e.set<CooldownSlowEffect>({3.f, .5f});
        return e;
    };
    auto plain = make(false);
    world.progress(.1f);
    EXPECT_NEAR(plain.get<DashState>().cooldownTimer, 0.9f, 1e-4f);
    plain.destruct();

    auto slowed = make(true);
    world.progress(.1f);
    EXPECT_NEAR(slowed.get<DashState>().cooldownTimer, 0.95f, 1e-4f);
}

class GammaOpeningShotTest : public ::testing::Test {
protected:
    flecs::world world;
    flecs::entity gamma;
    void SetUp() override {
        gDataRegistry.loadAll("data/");
        PhaseMovement = world.entity().add(flecs::Phase).depends_on(flecs::OnUpdate);
        PhaseCollision = world.entity().add(flecs::Phase).depends_on(PhaseMovement);
        PhaseCombat = world.entity().add(flecs::Phase).depends_on(PhaseCollision);
        gPoolManager.init(world);
        world.set<PoolManagerRef>({&gPoolManager});
        RegisterEnemyAISystem(world);
        world.entity()
            .add<ActiveTag>()
            .add<PlayerTag>()
            .set<TransformComponent>({0, 0})
            .set<VelocityComponent>({});
        const auto& d = gDataRegistry.getEnemy("gamma");
        AIState ai;
        ai.movementType = parseMovementType(d.movementType);
        ai.attackRange = d.attackRange;
        EnemyAIConfigureFromEnemyData(ai, d.speed, d.turnRate);
        ai.fireCooldown = 60.f; // far longer than the test, so only the opening shot can fire
        ai.fireTimer = 60.f;
        ai.fireBulletSpeed = 300.f;
        ai.fireBulletRadius = d.fireBulletRadius;
        ai.fireBulletDamage = d.fireBulletDamage;
        ai.fireBulletLifetime = d.fireBulletLifetime;
        ai.fireTelegraphTime = d.fireTelegraphTime;
        ai.openingShotPending = true;
        gamma = world.entity()
                    .add<ActiveTag>()
                    .add<EnemyTag>()
                    .set<TransformComponent>({900, 0}) // far outside its attack range
                    .set<VelocityComponent>({})
                    .set<HitboxComponent>({d.hitboxRadius})
                    .set<HPComponent>({d.hp, d.hp})
                    .set<AIState>(ai);
    }
    int bulletCount() {
        int n = 0;
        world.query_builder<>().with<EnemyBulletTag>().with<ActiveTag>().build().each([&](flecs::entity) { ++n; });
        return n;
    }
};

TEST_F(GammaOpeningShotTest, FiresOnceAtTheFirstTickWithoutRangeOrTelegraphThenFollowsItsCooldown) {
    world.progress(1.f / 60.f);
    EXPECT_EQ(bulletCount(), 1);
    EXPECT_FALSE(gamma.get<AIState>().openingShotPending);
    EXPECT_FLOAT_EQ(gamma.get<AIState>().telegraphTimer, 0.f); // no wind-up

    world.query_builder<const VelocityComponent>().with<EnemyBulletTag>().with<ActiveTag>().build().each(
        [](const VelocityComponent& v) {
            EXPECT_LT(v.vx, 0.f); // toward the player at the origin
            EXPECT_NEAR(std::hypot(v.vx, v.vy), 300.f, 1e-2f);
        });
    for (int i = 0; i < 30; ++i)
        world.progress(1.f / 60.f);
    EXPECT_EQ(bulletCount(), 1); // out of range and on cooldown: nothing more
}

namespace {
int aliveClouds(const ScreenNoiseController& n) {
    int c = 0;
    for (const FogCloud& f : n.clouds())
        c += f.alive && f.alpha > 0.f;
    return c;
}
} // namespace

TEST(ScreenNoiseFog, FillsInWhileDrivenAndFadesOutAfterwards) {
    ScreenNoiseController noise;
    noise.reset(5);
    ScreenNoiseTuning tuning;
    tuning.cloudCount = 6;
    EXPECT_FALSE(noise.active());
    for (int i = 0; i < 60 * 4; ++i)
        noise.update(1.f / 60.f, true, tuning);
    EXPECT_FLOAT_EQ(noise.level(), 1.f);
    EXPECT_GE(aliveClouds(noise), 4);
    for (int i = 0; i < 60 * 20; ++i)
        noise.update(1.f / 60.f, false, tuning);
    EXPECT_FALSE(noise.active());
}

TEST(ScreenNoiseFog, CloudsWanderBreatheAndChangeColour) {
    ScreenNoiseController noise;
    noise.reset(9);
    ScreenNoiseTuning tuning;
    tuning.cloudCount = 8;
    tuning.safeCoverage = 0.6f;
    noise.update(1.f / 60.f, true, tuning);
    const FogCloud first = noise.clouds()[0];
    float alphaLo = 1e9f, alphaHi = -1e9f, hueLo = 1e9f, hueHi = -1e9f, sizeLo = 1e9f, sizeHi = -1e9f;
    for (int i = 0; i < 60 * 40; ++i) {
        noise.update(1.f / 60.f, true, tuning);
        for (const FogCloud& c : noise.clouds()) {
            if (!c.alive)
                continue;
            alphaLo = std::min(alphaLo, c.alpha);
            alphaHi = std::max(alphaHi, c.alpha);
            hueLo = std::min(hueLo, c.hue);
            hueHi = std::max(hueHi, c.hue);
            sizeLo = std::min(sizeLo, c.diameter);
            sizeHi = std::max(sizeHi, c.diameter);
            EXPECT_GE(c.mix, 0.f);
            EXPECT_LE(c.mix, 1.f);
            EXPECT_NE(c.puffA, c.puffB);
        }
    }
    EXPECT_NE(noise.clouds()[0].x, first.x); // moved
    EXPECT_GT(alphaHi - alphaLo, 0.1f);      // breathes
    EXPECT_GE(hueLo, 160.f - 1e-3f);         // cold hues only
    EXPECT_LE(hueHi, 300.f + 1e-3f);
    EXPECT_GT(hueHi - hueLo, 60.f);          // and really sweeps
    EXPECT_GT(sizeHi - sizeLo, 79.f);        // sizes differ
}

TEST(ScreenNoiseFog, HigherThreatMeansMoreDenserFog) {
    auto mean = [](int count, float alphaMax) {
        ScreenNoiseController noise;
        noise.reset(3);
        ScreenNoiseTuning tuning;
        tuning.cloudCount = count;
        tuning.alphaMax = alphaMax;
        tuning.safeCoverage = 0.6f;
        float sum = 0.f;
        for (int i = 0; i < 60 * 30; ++i) {
            noise.update(1.f / 60.f, true, tuning);
            for (const FogCloud& c : noise.clouds())
                sum += c.alive ? c.alpha * c.diameter * c.diameter : 0.f;
        }
        return sum;
    };
    EXPECT_GT(mean(13, 0.58f), 2.f * mean(5, 0.36f));
}

TEST(ScreenNoiseFog, TheCentreOfTheViewNeverGoesPastTheCoverageCap) {
    ScreenNoiseController noise;
    noise.reset(1);
    ScreenNoiseTuning tuning;
    tuning.cloudCount = kMaxFogClouds; // the worst case: every slot, huge and thick
    tuning.diameterMin = 640.f;
    tuning.diameterMax = 720.f;
    tuning.alphaMax = 0.9f;
    tuning.speed = 60.f;
    tuning.safeCoverage = 0.4f;
    const float cx = tuning.viewWidth * 0.5f, cy = tuning.viewHeight * 0.5f;
    const float probes[5][2] = {{cx, cy},
                                {cx - tuning.safeRadius, cy},
                                {cx + tuning.safeRadius, cy},
                                {cx, cy - tuning.safeRadius},
                                {cx, cy + tuning.safeRadius}};
    float peak = 0.f;
    for (int i = 0; i < 60 * 60; ++i) {
        noise.update(1.f / 60.f, true, tuning);
        for (const auto& p : probes) {
            const float cover = noise.coverageBound(p[0], p[1]);
            peak = std::max(peak, cover);
            ASSERT_LE(cover, tuning.safeCoverage + 0.02f) << "frame " << i;
        }
    }
    EXPECT_GT(peak, 0.2f); // the guard trims the fog, it does not switch it off
}
