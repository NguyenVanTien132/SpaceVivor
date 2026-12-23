#include "gtest/gtest.h"
#include "core/ecs_world.hpp"
#include "core/spatial_hash.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/combat_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_cue.hpp"
#include "components/boss_abilities.hpp"
#include "components/bullet_effects.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "components/audio.hpp"
#include "components/hazards.hpp"
#include "core/spawn_director.hpp"
#include "progression/tech_tree.hpp"
#include "render/sprite_renderer.hpp" // SpriteType for the IsSpriteLoaded stub
#include "systems/upgrade_bonuses.hpp"
#include <array>
#include <iostream>

// We need these globals defined for linkage
ScreenShakeState gScreenShake;
PlayerHitFlashState gPlayerHitFlash;
PlayerBuffGlowState gPlayerBuffGlow;
HitStopState gHitStop;
TechTreeBonusState gTechTreeBonuses;
// Phase globals: defined here for the entire spacevivor_gtests executable
flecs::entity PhaseInput;
flecs::entity PhaseMovement;
flecs::entity PhaseCollision;
flecs::entity PhaseCombat;
flecs::entity PhaseAudio;

// Mock / Dummy functions that are referenced in combat_system.cpp
static int sAudioEventCount = 0;
static SoundId sLastSoundId = 0;
void EmitAudioEvent(SoundId soundId, float, float, float, uint8_t) {
    ++sAudioEventCount;
    sLastSoundId = soundId;
}
void SpawnDamageText(float, float, float, uint8_t, uint8_t, uint8_t, bool) {}
// Stub the sprite-loaded query for the headless test build (no GPU textures).
bool IsSpriteLoaded(SpriteType) {
    return false;
}

SpawnDirector gSpawnDirector;
int gStubThreatLevel = 1;
int SpawnDirector::threatLevel() const {
    return gStubThreatLevel;
}

TEST(EnemyDashDamageReduction, UsesJsonConfiguredBossAndRegularValues) {
    DataRegistry registry;
    registry.loadAll("data/");
    const auto& config = registry.getEnemyDashDamageReduction();

    EXPECT_FLOAT_EQ(config.bossReduction, 0.60f);
    EXPECT_FLOAT_EQ(config.regularEnemyReduction, 0.40f);
    EXPECT_FLOAT_EQ(EnemyDashDamageMultiplier(true, true, config), 0.40f);
    EXPECT_FLOAT_EQ(EnemyDashDamageMultiplier(false, true, config), 0.60f);
    EXPECT_FLOAT_EQ(EnemyDashDamageMultiplier(false, false, config), 1.0f);
}

class EnemyDashDamageReductionTest : public ::testing::Test {
protected:
    flecs::world world;

    void SetUp() override {
        gDataRegistry.loadAll("data/");
        world.set<DataRegistryRef>({&gDataRegistry});

        world.component<TransformComponent>();
        world.component<VelocityComponent>();
        world.component<HitboxComponent>();
        world.component<HPComponent>();
        world.component<BulletComponent>();
        world.component<AIState>();
        world.component<BossAbilitySet>();
        world.component<AOEData>();
        world.component<CriticalHitData>();
        world.component<DecoyData>();
        world.component<GameStats>();
        world.component<PlayerTag>();
        world.component<EnemyTag>();
        world.component<BossTag>();
        world.component<BulletTag>();
        world.component<ActiveTag>();

        gSpatialHash.reset(128.f);
        gPoolManager.init(world);
        world.set<PoolManagerRef>({&gPoolManager});
        ResetUpgradeBonuses();

        PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(flecs::OnUpdate);
        RegisterBulletHitSystem(world);
    }

    void TearDown() override {
        gSpatialHash.clear();
        ResetUpgradeBonuses();
    }
};

TEST_F(EnemyDashDamageReductionTest, ChargingBossTakesReducedDirectBulletDamage) {
    BossAbilitySet abilities{};
    abilities.isCharging = true;
    auto boss = world.entity("ChargingBoss")
                    .add<EnemyTag>()
                    .add<BossTag>()
                    .add<ActiveTag>()
                    .set<TransformComponent>({0.f, 0.f})
                    .set<HitboxComponent>({10.f})
                    .set<HPComponent>({100.f, 100.f})
                    .set<BossAbilitySet>(abilities);
    world.entity("Player").add<PlayerTag>().add<ActiveTag>().set<GameStats>({});
    world.entity("Bullet")
        .add<BulletTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({0.f, 0.f})
        .set<HitboxComponent>({2.f})
        .set<BulletComponent>({100.f, 1.f, 0.f});
    gSpatialHash.insert(boss.id(), 0.f, 0.f, 10.f);

    world.progress(0.016f);

    EXPECT_FLOAT_EQ(boss.get<HPComponent>().current, 60.f);
}

TEST_F(EnemyDashDamageReductionTest, FastBulletHitsFrontTargetAlongActualSegment) {
    auto far = world.entity()
                   .add<EnemyTag>()
                   .add<ActiveTag>()
                   .set<TransformComponent>({200, 0})
                   .set<HitboxComponent>({8.8f})
                   .set<HPComponent>({100, 100});
    auto near = world.entity()
                    .add<EnemyTag>()
                    .add<ActiveTag>()
                    .set<TransformComponent>({100, 0})
                    .set<HitboxComponent>({8.8f})
                    .set<HPComponent>({100, 100});
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    bullet.add<ActiveTag>()
        .set<TransformComponent>({400, 0})
        .set<MotionSegmentComponent>({0, 0, true})
        .set<HitboxComponent>({2})
        .set<BulletComponent>({30, 1, 8000});
    gSpatialHash.insert(far.id(), 200, 0, 8.8f);
    gSpatialHash.insert(near.id(), 100, 0, 8.8f);
    world.progress(.05f);
    EXPECT_FLOAT_EQ(near.get<HPComponent>().current, 70);
    EXPECT_FLOAT_EQ(far.get<HPComponent>().current, 100);
    EXPECT_FALSE(bullet.has<ActiveTag>());
    EXPECT_FALSE(bullet.get<MotionSegmentComponent>().valid);
}

TEST_F(EnemyDashDamageReductionTest, SweptCollisionIncludesMovingTargetAndMissesOffAxis) {
    auto crossing = world.entity()
                        .add<EnemyTag>()
                        .add<ActiveTag>()
                        .set<TransformComponent>({100, 100})
                        .set<MotionSegmentComponent>({100, -100, true})
                        .set<HitboxComponent>({8.8f})
                        .set<HPComponent>({100, 100});
    auto miss = world.entity()
                    .add<EnemyTag>()
                    .add<ActiveTag>()
                    .set<TransformComponent>({60, 30})
                    .set<HitboxComponent>({8.8f})
                    .set<HPComponent>({100, 100});
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    bullet.add<ActiveTag>()
        .set<TransformComponent>({200, 0})
        .set<MotionSegmentComponent>({0, 0, true})
        .set<HitboxComponent>({2})
        .set<BulletComponent>({30, 1, 4000});
    gSpatialHash.insert(crossing.id(), 100, 100, 8.8f);
    gSpatialHash.insert(miss.id(), 60, 30, 8.8f);
    world.progress(.05f);
    EXPECT_FLOAT_EQ(crossing.get<HPComponent>().current, 70);
    EXPECT_FLOAT_EQ(miss.get<HPComponent>().current, 100);
}

TEST_F(EnemyDashDamageReductionTest, LifetimeClipsSegmentAndExpiryExplosionPosition) {
    auto before = world.entity()
                      .add<EnemyTag>()
                      .add<ActiveTag>()
                      .set<TransformComponent>({80, 0})
                      .set<HitboxComponent>({8.8f})
                      .set<HPComponent>({100, 100});
    auto beyond = world.entity()
                      .add<EnemyTag>()
                      .add<ActiveTag>()
                      .set<TransformComponent>({180, 0})
                      .set<HitboxComponent>({8.8f})
                      .set<HPComponent>({100, 100});
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    bullet.add<ActiveTag>()
        .set<TransformComponent>({400, 0})
        .set<MotionSegmentComponent>({0, 0, true})
        .set<HitboxComponent>({2})
        .set<BulletComponent>({30, .0125f, 8000});
    gSpatialHash.insert(before.id(), 80, 0, 8.8f);
    gSpatialHash.insert(beyond.id(), 180, 0, 8.8f);
    world.progress(.05f);
    EXPECT_FLOAT_EQ(before.get<HPComponent>().current, 70);
    EXPECT_FLOAT_EQ(beyond.get<HPComponent>().current, 100);
    auto expired = gPoolManager.acquire(PoolType::Bullet);
    expired.add<ActiveTag>()
        .set<TransformComponent>({400, 0})
        .set<MotionSegmentComponent>({0, 0, true})
        .set<HitboxComponent>({2})
        .set<BulletComponent>({30, .0125f, 8000})
        .set<DecoyData>({200})
        .set<AOEData>({25, .1f, true});
    world.progress(.05f);
    EXPECT_FLOAT_EQ(before.get<HPComponent>().current, 60);
    EXPECT_FLOAT_EQ(beyond.get<HPComponent>().current, 100);
}

TEST_F(EnemyDashDamageReductionTest, FreshProjectileDoesNotSweepPastTargetHistory) {
    auto enemy = world.entity()
                     .add<EnemyTag>()
                     .add<ActiveTag>()
                     .set<TransformComponent>({100, 100})
                     .set<MotionSegmentComponent>({100, -100, true})
                     .set<HitboxComponent>({8.8f})
                     .set<HPComponent>({100, 100});
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    bullet.add<ActiveTag>().set<TransformComponent>({100, 0}).set<HitboxComponent>({2}).set<BulletComponent>(
        {30, 1, 8000});
    gSpatialHash.insert(enemy.id(), 100, 100, 8.8f);
    world.progress(.05f);
    EXPECT_FLOAT_EQ(enemy.get<HPComponent>().current, 100);
}

TEST_F(EnemyDashDamageReductionTest, SweptRicochetReturnsToContactAndConsumesOneCharge) {
    auto enemy = world.entity()
                     .add<EnemyTag>()
                     .add<ActiveTag>()
                     .set<TransformComponent>({100, 0})
                     .set<HitboxComponent>({10})
                     .set<HPComponent>({100, 100});
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    bullet.add<ActiveTag>()
        .set<TransformComponent>({400, 0})
        .set<MotionSegmentComponent>({0, 0, true})
        .set<HitboxComponent>({2})
        .set<BulletComponent>({30, 1, 8000})
        .set<VelocityComponent>({8000, 0})
        .set<RicochetData>({3, .25f});
    gSpatialHash.insert(enemy.id(), 100, 0, 10);
    world.progress(.05f);
    EXPECT_FLOAT_EQ(enemy.get<HPComponent>().current, 70);
    EXPECT_EQ(bullet.get<RicochetData>().remaining, 2);
    EXPECT_NEAR(bullet.get<TransformComponent>().x, 87.99f, .001f);
    EXPECT_NEAR(bullet.get<VelocityComponent>().vx, -10000, .1f);
    EXPECT_TRUE(bullet.has<ActiveTag>());
}

TEST_F(EnemyDashDamageReductionTest, SweptPiercingHitsTwoDistinctTargetsOnce) {
    auto rear = world.entity()
                    .add<EnemyTag>()
                    .add<ActiveTag>()
                    .set<TransformComponent>({200, 0})
                    .set<HitboxComponent>({10})
                    .set<HPComponent>({100, 100});
    auto front = world.entity()
                     .add<EnemyTag>()
                     .add<ActiveTag>()
                     .set<TransformComponent>({100, 0})
                     .set<HitboxComponent>({10})
                     .set<HPComponent>({100, 100});
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    PierceData pierce{};
    pierce.remaining = 3;
    bullet.add<ActiveTag>()
        .set<TransformComponent>({400, 0})
        .set<MotionSegmentComponent>({0, 0, true})
        .set<HitboxComponent>({2})
        .set<BulletComponent>({30, 1, 8000})
        .set<PierceData>(pierce);
    gSpatialHash.insert(rear.id(), 200, 0, 10);
    gSpatialHash.insert(front.id(), 100, 0, 10);
    world.progress(.05f);
    EXPECT_FLOAT_EQ(front.get<HPComponent>().current, 70);
    EXPECT_FLOAT_EQ(rear.get<HPComponent>().current, 70);
    EXPECT_EQ(bullet.get<PierceData>().hitCount, 2);
    EXPECT_EQ(bullet.get<PierceData>().hitSet[0], front.id());
    EXPECT_EQ(bullet.get<PierceData>().remaining, 1);
    world.progress(.05f); // same segment must not hit a tracked target again
    EXPECT_FLOAT_EQ(front.get<HPComponent>().current, 70);
    EXPECT_FLOAT_EQ(rear.get<HPComponent>().current, 70);
}

TEST_F(EnemyDashDamageReductionTest, SweptPiercingCanPierceMoreThan32Targets) {
    constexpr int kTargetCount = 40;
    std::vector<flecs::entity> enemies;
    enemies.reserve(kTargetCount);
    for (int i = 0; i < kTargetCount; ++i) {
        float x = 50.f + i * 25.f;
        auto enemy = world.entity()
                         .add<EnemyTag>()
                         .add<ActiveTag>()
                         .set<TransformComponent>({x, 0.f})
                         .set<HitboxComponent>({10.f})
                         .set<HPComponent>({100.f, 100.f});
        gSpatialHash.insert(enemy.id(), x, 0.f, 10.f);
        enemies.push_back(enemy);
    }
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    PierceData pierce{};
    pierce.remaining = 9999;
    bullet.add<ActiveTag>()
        .set<TransformComponent>({1200.f, 0.f})
        .set<MotionSegmentComponent>({0.f, 0.f, true})
        .set<HitboxComponent>({2.f})
        .set<BulletComponent>({30.f, 1.f, 8000.f})
        .set<PierceData>(pierce);

    world.progress(.05f);
    EXPECT_EQ(bullet.get<PierceData>().hitCount, kTargetCount);
    for (int i = 0; i < kTargetCount; ++i) {
        EXPECT_FLOAT_EQ(enemies[i].get<HPComponent>().current, 70.f);
    }
}

TEST_F(EnemyDashDamageReductionTest, DashingEnemyTakesReducedAoeDamage) {
    AIState ai{};
    ai.movementType = AIMovementType::StateMachine;
    ai.phase = 2;
    auto enemy = world.entity("DashingEnemy")
                     .add<EnemyTag>()
                     .add<ActiveTag>()
                     .set<TransformComponent>({10.f, 0.f})
                     .set<HitboxComponent>({10.f})
                     .set<HPComponent>({100.f, 100.f})
                     .set<AIState>(ai);
    world.entity("Player").add<PlayerTag>().add<ActiveTag>().set<GameStats>({});
    world.entity("AoeBullet")
        .add<BulletTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({0.f, 0.f})
        .set<HitboxComponent>({2.f})
        .set<BulletComponent>({100.f, 0.001f, 0.f})
        .set<AOEData>({20.f, 1.f, true});
    gSpatialHash.insert(enemy.id(), 10.f, 0.f, 10.f);

    world.progress(0.016f);

    EXPECT_FLOAT_EQ(enemy.get<HPComponent>().current, 40.f);
}

TEST_F(EnemyDashDamageReductionTest, ExpiringDecoyDamagesRegularEnemyButNotBoss) {
    auto enemy = world.entity("DecoyExplosionEnemy")
                     .add<EnemyTag>()
                     .add<ActiveTag>()
                     .set<TransformComponent>({10.f, 0.f})
                     .set<HitboxComponent>({10.f})
                     .set<HPComponent>({400.f, 500.f});
    auto boss = world.entity("DecoyExplosionBoss")
                    .add<EnemyTag>()
                    .add<BossTag>()
                    .add<ActiveTag>()
                    .set<TransformComponent>({10.f, 0.f})
                    .set<HitboxComponent>({10.f})
                    .set<HPComponent>({500.f, 500.f});
    world.entity("PlayerForDecoyExplosion").add<PlayerTag>().add<ActiveTag>().set<GameStats>({});
    world.entity("ExpiringUltimateDecoy")
        .add<BulletTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({0.f, 0.f})
        .set<HitboxComponent>({2.f})
        .set<BulletComponent>({400.f, 0.001f, 0.f})
        .set<AOEData>({20.f, 0.5f, true})
        .set<DecoyData>({200.f});
    gSpatialHash.insert(enemy.id(), 10.f, 0.f, 10.f);
    gSpatialHash.insert(boss.id(), 10.f, 0.f, 10.f);

    world.progress(0.016f);

    EXPECT_FLOAT_EQ(enemy.get<HPComponent>().current, 150.f);
    EXPECT_FLOAT_EQ(boss.get<HPComponent>().current, 500.f);
}

TEST_F(EnemyDashDamageReductionTest, OnHitAoeSharesTheProjectileCriticalRoll) {
    auto directTarget = world.entity("CriticalAoeDirectTarget")
                            .add<EnemyTag>()
                            .add<ActiveTag>()
                            .set<TransformComponent>({0.f, 0.f})
                            .set<HitboxComponent>({10.f})
                            .set<HPComponent>({200.f, 200.f});
    auto nearbyTarget = world.entity("CriticalAoeNearbyTarget")
                            .add<EnemyTag>()
                            .add<ActiveTag>()
                            .set<TransformComponent>({10.f, 0.f})
                            .set<HitboxComponent>({10.f})
                            .set<HPComponent>({200.f, 200.f});
    world.entity("PlayerForCriticalAoe").add<PlayerTag>().add<ActiveTag>().set<GameStats>({});
    world.entity("CriticalAoeBullet")
        .add<BulletTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({0.f, 0.f})
        .set<HitboxComponent>({2.f})
        .set<BulletComponent>({20.f, 1.f, 0.f})
        .set<CriticalHitData>({1.f, 2.f})
        .set<AOEData>({20.f, 0.5f, false});
    gSpatialHash.insert(directTarget.id(), 0.f, 0.f, 10.f);
    gSpatialHash.insert(nearbyTarget.id(), 10.f, 0.f, 10.f);

    world.progress(0.016f);

    // Direct target: 40 critical direct damage + 20 critical AOE damage.
    EXPECT_FLOAT_EQ(directTarget.get<HPComponent>().current, 140.f);
    EXPECT_FLOAT_EQ(nearbyTarget.get<HPComponent>().current, 180.f);
}

TEST(CombatSystemTest, ContactDamageCalculation) {
    flecs::world world;

    // Load configs and register resources
    DataRegistry dr;
    dr.loadAll("data/");
    world.set<DataRegistryRef>({&dr});

    SpatialHash sh(128.f);
    world.set<SpatialHashRef>({&sh});

    // Register components
    world.component<TransformComponent>();
    world.component<HitboxComponent>();
    world.component<HPComponent>();
    world.component<DashState>();
    world.component<GameStats>();
    world.component<PlayerTag>();
    world.component<ActiveTag>();
    world.component<EnemyTag>();
    world.component<DeadTag>();
    world.component<ResultScreenState>();
    world.component<ResultSnapshot>();
    world.component<PlayerWeapons>();
    world.component<RenderComponent>();
    world.component<ExplosionFx>();
    world.component<ExplosionFxTag>();
    gPoolManager.init(world);
    world.set<PoolManagerRef>({&gPoolManager});

    PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(flecs::OnUpdate);
    RegisterCombatSystem(world);

    // Create player
    auto player = world.entity("TestPlayer")
                      .add<PlayerTag>()
                      .add<ActiveTag>()
                      .set<TransformComponent>({100.f, 100.f})
                      .set<HitboxComponent>({10.f})
                      .set<HPComponent>({100.f, 100.f})
                      .set<DashState>({})
                      .set<GameStats>({})
                      .set<ResultScreenState>({});

    // Create enemy overlapping the player
    auto enemy = world.entity("TestEnemy")
                     .add<EnemyTag>()
                     .add<ActiveTag>()
                     .set<TransformComponent>({105.f, 105.f}) // Distance is ~7.07, overlap is true (radius 10+10=20)
                     .set<HitboxComponent>({10.f})
                     .set<HPComponent>({50.f, 50.f});

    // Populate spatial hash
    sh.clear();
    sh.insert(enemy.id(), 105.f, 105.f, 10.f);

    // Reset combat tick interval state
    ResetCombatSystemState();

    // Progress world to trigger a contact damage tick (tick interval is 0.5s in config, 1.0s is way past it)
    world.progress(1.0f);

    // Check player HP decreased
    const HPComponent* hp = player.try_get<HPComponent>();
    ASSERT_NE(hp, nullptr);
    EXPECT_LT(hp->current, 100.f);
}

// One contact tick against a single overlapping enemy. A negative scale leaves ContactDamageScale off.
static float SimulateContactDamage(float enemyRadius, float scale, bool isBoss) {
    DataRegistry dr;
    dr.loadAll("data/");
    flecs::world world;
    world.set<DataRegistryRef>({&dr});
    SpatialHash sh(128.f);
    world.set<SpatialHashRef>({&sh});

    PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(flecs::OnUpdate);
    RegisterCombatSystem(world);

    const auto player = world.entity("ContactPlayer")
                            .add<PlayerTag>()
                            .add<ActiveTag>()
                            .set<TransformComponent>({100.f, 100.f})
                            .set<HitboxComponent>({10.f})
                            .set<HPComponent>({1000.f, 1000.f})
                            .set<DashState>({})
                            .set<GameStats>({})
                            .set<ResultScreenState>({});
    auto enemy = world.entity("ContactEnemy")
                     .add<EnemyTag>()
                     .add<ActiveTag>()
                     .set<TransformComponent>({100.f, 100.f})
                     .set<HitboxComponent>({enemyRadius})
                     .set<HPComponent>({1000.f, 1000.f});
    if (isBoss)
        enemy.add<BossTag>();
    if (scale >= 0.f)
        enemy.set<ContactDamageScale>({scale});

    sh.insert(enemy.id(), 100.f, 100.f, enemyRadius);
    ResetUpgradeBonuses();
    ResetCombatSystemState(0xC0111DEULL);
    // One step just past the tick interval, so exactly one contact tick lands.
    world.progress(dr.getContactDamage().tickInterval + 0.01f);
    return 1000.f - player.get<HPComponent>().current;
}

// A contact tick costs size_coeff * hitbox radius * ContactDamageScale; without the component the
// scale is 1. A larger hitbox therefore hits harder, and a scale of 0 turns contact damage off.
TEST(CombatSystemTest, ContactDamageIsSizeCoeffTimesRadiusTimesScale) {
    DataRegistry dr;
    dr.loadAll("data/");
    const float coeff = dr.getContactDamage().sizeCoeff;
    ASSERT_GT(coeff, 0.f);
    const EnemyData& boss = dr.getEnemy("boss");
    struct ContactCase {
        const char* name;
        float radius;
        bool isBoss;
    };
    const std::array<ContactCase, 6> cases{{
        {"Mimic", dr.getEnemy("mimic").hitboxRadius, false},
        {"Beta", dr.getEnemy("beta").hitboxRadius, false},
        {"Hollow", dr.getEnemy("hollow").hitboxRadius, false},
        {"Gamma", dr.getEnemy("gamma").hitboxRadius, false},
        {"Easy boss", boss.easySize, true},
        {"Hard boss", boss.hardSize, true},
    }};

    for (const ContactCase& testCase : cases) {
        SCOPED_TRACE(testCase.name);
        const float full = coeff * testCase.radius;
        ASSERT_GT(full, 0.f);
        EXPECT_NEAR(SimulateContactDamage(testCase.radius, -1.f, testCase.isBoss), full, 0.0002f);
        EXPECT_NEAR(SimulateContactDamage(testCase.radius, 1.f, testCase.isBoss), full, 0.0002f);
        EXPECT_NEAR(SimulateContactDamage(testCase.radius, 0.5f, testCase.isBoss), full * 0.5f, 0.0002f);
        EXPECT_FLOAT_EQ(SimulateContactDamage(testCase.radius, 0.f, testCase.isBoss), 0.f);
    }
}

// An enemy at 0 HP keeps ActiveTag until CombatSystem releases it later in the same step.
TEST(CombatSystemTest, EnemyAtZeroHpDealsNoContactDamage) {
    const auto hpLostToContact = [](float enemyHp) {
        DataRegistry dr;
        dr.loadAll("data/");
        flecs::world world;
        world.set<DataRegistryRef>({&dr});
        SpatialHash sh(128.f);
        world.set<SpatialHashRef>({&sh});
        gPoolManager.init(world);
        world.set<PoolManagerRef>({&gPoolManager});
        PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(flecs::OnUpdate);
        RegisterCombatSystem(world);

        const auto player = world.entity("ContactPlayer")
                                .add<PlayerTag>()
                                .add<ActiveTag>()
                                .set<TransformComponent>({100.f, 100.f})
                                .set<HitboxComponent>({10.f})
                                .set<HPComponent>({1000.f, 1000.f})
                                .set<DashState>({})
                                .set<GameStats>({})
                                .set<ResultScreenState>({});
        auto enemy = gPoolManager.acquire(PoolType::Enemy);
        enemy.add<EnemyTag>()
            .add<ActiveTag>()
            .set<TransformComponent>({100.f, 100.f})
            .set<HitboxComponent>({20.f})
            .set<HPComponent>({enemyHp, 1000.f});
        sh.insert(enemy.id(), 100.f, 100.f, 20.f);
        ResetUpgradeBonuses();
        ResetCombatSystemState(0xC0111DEULL);
        world.progress(dr.getContactDamage().tickInterval + 0.01f);
        return 1000.f - player.get<HPComponent>().current;
    };
    EXPECT_GT(hpLostToContact(1000.f), 0.f);
    EXPECT_FLOAT_EQ(hpLostToContact(0.f), 0.f);
}

TEST(CombatSystemTest, PlayerDeathStateSnapshot) {
    flecs::world world;

    DataRegistry dr;
    dr.loadAll("data/");
    world.set<DataRegistryRef>({&dr});

    SpatialHash sh(128.f);
    world.set<SpatialHashRef>({&sh});

    world.component<TransformComponent>();
    world.component<HitboxComponent>();
    world.component<HPComponent>();
    world.component<DashState>();
    world.component<GameStats>();
    world.component<PlayerTag>();
    world.component<ActiveTag>();
    world.component<EnemyTag>();
    world.component<DeadTag>();
    world.component<ResultScreenState>();
    world.component<ResultSnapshot>();
    world.component<PlayerWeapons>();
    gPoolManager.init(world);
    world.set<PoolManagerRef>({&gPoolManager});

    PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(flecs::OnUpdate);
    RegisterCombatSystem(world);

    // Create player with 0 HP.
    // Set GameStats via named fields: aggregate order is
    // {xp, gemsCollected, killCount, bossKills, ...}, so positional init is
    // easy to mislabel — assign explicitly to stay correct if fields reorder.
    GameStats deadStats{};
    deadStats.xp = 10.f;
    deadStats.gemsCollected = 5;
    deadStats.killCount = 20;
    deadStats.bossKills = 1;

    auto player = world.entity("DeadPlayer")
                      .add<PlayerTag>()
                      .add<ActiveTag>()
                      .set<TransformComponent>({100.f, 100.f})
                      .set<HitboxComponent>({10.f})
                      .set<HPComponent>({0.f, 100.f})
                      .set<DashState>({})
                      .set<RenderComponent>({10.f, 0, 200, 255, 255})
                      .set<GameStats>(deadStats)
                      .set<ResultScreenState>({});

    gScreenShake = {};
    sAudioEventCount = 0;
    sLastSoundId = 0;
    ClearVfxCues();

    world.progress(0.1f);

    // Death is latched immediately, but Result waits for drift and fade.
    const ResultScreenState* rss = player.try_get<ResultScreenState>();
    ASSERT_NE(rss, nullptr);
    EXPECT_TRUE(rss->triggered);
    EXPECT_FALSE(rss->active);

    // Snapshot should match GameStats
    const ResultSnapshot* snap = player.try_get<ResultSnapshot>();
    ASSERT_NE(snap, nullptr);
    EXPECT_EQ(snap->kills, 20);
    EXPECT_EQ(snap->bossKills, 1);
    EXPECT_EQ(snap->gems, 5);
    EXPECT_EQ(player.get<RenderComponent>().a, 0);
    EXPECT_EQ(VfxCueSize(), 0);
    EXPECT_EQ(sAudioEventCount, 1);
    EXPECT_EQ(sLastSoundId, SoundID::kPlayerDeath);
    EXPECT_GT(gScreenShake.timer, 0.f);
    EXPECT_EQ(world.query_builder<const ExplosionFx>().with<ExplosionFxTag>().build().count(), 2);
}

TEST(CombatSystemTest, ReviveConsumesChargeAndEmitsNonTextFeedback) {
    flecs::world world;

    DataRegistry dr;
    dr.loadAll("data/");
    world.set<DataRegistryRef>({&dr});

    SpatialHash sh(128.f);
    world.set<SpatialHashRef>({&sh});

    world.component<TransformComponent>();
    world.component<HitboxComponent>();
    world.component<HPComponent>();
    world.component<DashState>();
    world.component<GameStats>();
    world.component<PlayerTag>();
    world.component<ActiveTag>();
    world.component<EnemyTag>();
    world.component<DeadTag>();
    world.component<ResultScreenState>();
    world.component<ResultSnapshot>();
    world.component<PlayerWeapons>();
    world.component<ExplosionFx>();
    world.component<ExplosionFxTag>();
    gPoolManager.init(world);
    world.set<PoolManagerRef>({&gPoolManager});

    PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(flecs::OnUpdate);
    RegisterCombatSystem(world);

    ResetUpgradeBonuses();
    gUpgradeBonuses.reviveAvailable = true;
    gScreenShake = {};
    sAudioEventCount = 0;
    sLastSoundId = 0;
    ClearVfxCues();

    auto player = world.entity("RevivingPlayer")
                      .add<PlayerTag>()
                      .add<ActiveTag>()
                      .set<TransformComponent>({100.f, 100.f})
                      .set<HitboxComponent>({10.f})
                      .set<HPComponent>({0.f, 100.f})
                      .set<DashState>({})
                      .set<GameStats>({})
                      .set<ResultScreenState>({});

    world.progress(0.1f);

    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, dr.getPlayer().reviveHpRestore);
    EXPECT_TRUE(player.get<DashState>().iframeActive);
    EXPECT_FLOAT_EQ(player.get<DashState>().iframeTimer, dr.getPlayer().reviveIframeDuration);
    EXPECT_TRUE(gUpgradeBonuses.reviveConsumed);
    EXPECT_FALSE(IsReviveReady());
    EXPECT_FALSE(player.get<ResultScreenState>().triggered);
    EXPECT_EQ(VfxCueSize(), 0);
    EXPECT_EQ(sAudioEventCount, 1);
    EXPECT_EQ(sLastSoundId, SoundID::kLevelUp);
    EXPECT_GT(gScreenShake.timer, 0.f);
    EXPECT_EQ(world.query_builder<const ExplosionFx>().with<ExplosionFxTag>().build().count(), 1);

    ResetUpgradeBonuses();
}

// Bullet-behaviour mods applied at hit time: PointBlank, FrostRounds, Blast.
class BulletModsHitTest : public EnemyDashDamageReductionTest {
protected:
    flecs::entity AddEnemy(float x, float hp = 200.f, float radius = 10.f) {
        auto enemy = world.entity()
                         .add<EnemyTag>()
                         .add<ActiveTag>()
                         .set<TransformComponent>({x, 0.f})
                         .set<HitboxComponent>({radius})
                         .set<HPComponent>({hp, hp});
        gSpatialHash.insert(enemy.id(), x, 0.f, radius);
        return enemy;
    }

    flecs::entity AddBullet(float x, bool acceptsMods, bool allowsBlast) {
        BulletComponent data{};
        data.damage = 100.f;
        data.lifetime = 1.f;
        data.acceptsMods = acceptsMods;
        data.allowsBlast = allowsBlast;
        return world.entity()
            .add<BulletTag>()
            .add<ActiveTag>()
            .set<TransformComponent>({x, 0.f})
            .set<HitboxComponent>({2.f})
            .set<BulletComponent>(data);
    }

    void SetUp() override {
        EnemyDashDamageReductionTest::SetUp();
        world.entity("Player").add<PlayerTag>().add<ActiveTag>().set<GameStats>({});
    }
};

TEST_F(BulletModsHitTest, PointBlankBoostsCloseTargetsOnly) {
    PlayerUpgrades ug{};
    ug.stacks[static_cast<int>(UpgradeID::PointBlank)] = 1;
    RecomputeUpgradeBonuses(ug);
    gPlayerX = 0.f;
    gPlayerY = 0.f;

    auto close = AddEnemy(100.f); // edge at 90: inside the range
    AddBullet(100.f, true, false);
    auto far = AddEnemy(600.f); // edge at 590: outside
    AddBullet(600.f, true, false);

    world.progress(0.016f);

    EXPECT_FLOAT_EQ(close.get<HPComponent>().current, 200.f - 110.f);
    EXPECT_FLOAT_EQ(far.get<HPComponent>().current, 200.f - 100.f);
}

TEST_F(BulletModsHitTest, BulletsThatRejectModsGetNoPointBlankOrFrost) {
    PlayerUpgrades ug{};
    ug.stacks[static_cast<int>(UpgradeID::PointBlank)] = 1;
    ug.stacks[static_cast<int>(UpgradeID::FrostRounds)] = 1;
    RecomputeUpgradeBonuses(ug);

    auto enemy = AddEnemy(100.f);
    AddBullet(100.f, false, false);
    world.progress(0.016f);

    EXPECT_FLOAT_EQ(enemy.get<HPComponent>().current, 100.f);
    EXPECT_FALSE(enemy.has<HazardSlowEffect>());
}

TEST_F(BulletModsHitTest, FrostSlowsEnemiesAndBossesGetHalfTheEffect) {
    PlayerUpgrades ug{};
    ug.stacks[static_cast<int>(UpgradeID::FrostRounds)] = 2; // x0.7
    RecomputeUpgradeBonuses(ug);

    auto enemy = AddEnemy(100.f);
    AddBullet(100.f, true, false);
    auto boss = AddEnemy(600.f);
    boss.add<BossTag>();
    AddBullet(600.f, true, false);

    world.progress(0.016f);

    ASSERT_TRUE(enemy.has<HazardSlowEffect>());
    EXPECT_FLOAT_EQ(enemy.get<HazardSlowEffect>().multiplier, 0.7f);
    EXPECT_FLOAT_EQ(enemy.get<HazardSlowEffect>().remainingSeconds, 1.2f);
    ASSERT_TRUE(boss.has<HazardSlowEffect>());
    EXPECT_FLOAT_EQ(boss.get<HazardSlowEffect>().multiplier, 0.85f);
}

TEST_F(BulletModsHitTest, FrostDoesNotInterruptADashingEnemy) {
    PlayerUpgrades ug{};
    ug.stacks[static_cast<int>(UpgradeID::FrostRounds)] = 1;
    RecomputeUpgradeBonuses(ug);

    AIState ai{};
    ai.movementType = AIMovementType::StateMachine;
    ai.phase = 2;
    auto enemy = AddEnemy(100.f);
    enemy.set<AIState>(ai);
    AddBullet(100.f, true, false);

    world.progress(0.016f);
    EXPECT_FALSE(enemy.has<HazardSlowEffect>());
}

TEST_F(BulletModsHitTest, BlastProcHurtsNeighboursForAFractionOfBulletDamage) {
    gUpgradeBonuses.cardBlastChance = 1.f;
    auto target = AddEnemy(0.f);
    auto neighbour = AddEnemy(30.f);
    auto distant = AddEnemy(400.f);
    AddBullet(0.f, true, true);

    world.progress(0.016f);

    const float blast = 100.f * gDataRegistry.getUpgradeTuning().blastDamageMult;
    EXPECT_FLOAT_EQ(target.get<HPComponent>().current, 200.f - 100.f - blast);
    EXPECT_FLOAT_EQ(neighbour.get<HPComponent>().current, 200.f - blast);
    EXPECT_FLOAT_EQ(distant.get<HPComponent>().current, 200.f);
}

TEST_F(BulletModsHitTest, BlastNeverFiresWithoutTheChanceOrTheBulletsConsent) {
    auto target = AddEnemy(0.f);
    auto neighbour = AddEnemy(30.f);
    AddBullet(0.f, true, true); // chance is zero
    world.progress(0.016f);
    EXPECT_FLOAT_EQ(neighbour.get<HPComponent>().current, 200.f);

    gUpgradeBonuses.cardBlastChance = 1.f;
    AddBullet(0.f, true, false); // on-kill bullet: allowsBlast off
    world.progress(0.016f);
    EXPECT_FLOAT_EQ(neighbour.get<HPComponent>().current, 200.f);
    EXPECT_LT(target.get<HPComponent>().current, 200.f);
}

TEST_F(BulletModsHitTest, BlastProcDamagesLargeEnemyWhoseHitboxIntersectsExplosion) {
    gUpgradeBonuses.cardBlastChance = 1.f;
    auto target = AddEnemy(0.f);
    auto largeEnemy = world.entity()
                          .add<EnemyTag>()
                          .add<ActiveTag>()
                          .set<TransformComponent>({55.f, 0.f})
                          .set<HitboxComponent>({30.f})
                          .set<HPComponent>({500.f, 500.f});
    gSpatialHash.insert(largeEnemy.id(), 55.f, 0.f, 30.f);
    AddBullet(0.f, true, true);

    world.progress(0.016f);

    const float blast = 100.f * gDataRegistry.getUpgradeTuning().blastDamageMult;
    EXPECT_FLOAT_EQ(largeEnemy.get<HPComponent>().current, 500.f - blast);
}
