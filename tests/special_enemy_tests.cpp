#include "gtest/gtest.h"
#include "components/special_enemies.hpp"
#include "components/hazards.hpp"
#include "components/gameplay.hpp"
#include "components/combat.hpp"
#include "components/physics.hpp"
#include "components/transform.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "components/ability_effects.hpp"
#include "systems/special_enemy_system.hpp"
#include "systems/suppression.hpp"
#include "systems/hazard_system.hpp"

namespace hazard_detail {
flecs::entity spawnBlackHoleInternal(flecs::world& world, float x, float y);
}
#include "systems/spatial_hash_system.hpp"
#include "systems/movement_system.hpp"
#include "systems/enemy_ai_system.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "systems/combat_system.hpp"
#include "systems/devtool_state.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "render/camera_state.hpp"
#include <cmath>

class SpecialEnemyTest : public ::testing::Test {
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
        RegisterHazardMotionRestoreSystem(world);
        RegisterEnemyAISystem(world);
        RegisterSpecialEnemyMovementSystem(world);
        RegisterHazardMovementSystem(world);
        RegisterMovementSystem(world);
        RegisterSpatialHashSystem(world);
        RegisterSpecialEnemyCombatSystem(world);
        RegisterCombatSystem(world);
        RegisterHazardCombatSystem(world);
        ResetHazardsForNewRun(world, 12345);
        player = world.entity()
                     .add<ActiveTag>()
                     .add<PlayerTag>()
                     .set<TransformComponent>({500, 0})
                     .set<VelocityComponent>({})
                     .set<HitboxComponent>({15.6f})
                     .set<HPComponent>({300, 300})
                     .set<DashState>({})
                     .set<GameStats>({});
        gSpatialHash.reset(128);
        world.progress(.001f); // public hazard spawns require an active simulation delta
    }
    flecs::entity enemy(const char* id, float x = 0, float y = 0) {
        const auto& d = gDataRegistry.getEnemy(id);
        AIState ai;
        EnemyAIConfigureFromEnemyData(ai, d.speed, d.turnRate);
        ai.movementType = parseMovementType(d.movementType);
        SpecialEnemyState s;
        s.tuning = d.mechanic;
        auto e = gPoolManager.acquire(PoolType::Enemy);
        e.add<ActiveTag>()
            .add<EnemyTag>()
            .set<TransformComponent>({x, y})
            .set<VelocityComponent>({})
            .set<HitboxComponent>({d.hitboxRadius})
            .set<HPComponent>({d.hp, d.hp})
            .set<AIState>(ai)
            .set<GemDropWeights>({100, 0, 0})
            .set<ContactDamageScale>({0})
            .set<SpecialEnemyState>(s);
        return e;
    }
    void tick(float seconds, float dt = .02f) {
        for (int i = 0; i < int(std::round(seconds / dt)); ++i)
            world.progress(dt);
    }
    void poison(float warning = 0, float lifetime = 10) {
        auto& s = world.ensure<SpecialEnemyWorld>();
        s.trails.push_back({480, 0, 520, 0, 18, 0, lifetime, warning, 12, .2f});
    }
};

TEST_F(SpecialEnemyTest, ConfigUsesBetaPursuitAndNoNewTypeQuotas) {
    for (const char* id : {"carrier", "toxic", "bomber"}) {
        const auto& d = gDataRegistry.getEnemy(id);
        EXPECT_GE(d.spawnCost, 4);
        EXPECT_GE(d.unlockLevel, 3);
        EXPECT_NE(d.mechanic.kind, EnemyMechanic::None);
    }
    EXPECT_EQ(gDataRegistry.getEnemy("toxic").movementType, gDataRegistry.getEnemy("beta").movementType);
}
TEST_F(SpecialEnemyTest, LargeRockChanceRisesAndSaturates) {
    const auto& d = gDataRegistry.getEnemy("carrier");
    EXPECT_FLOAT_EQ(CarrierLargeRockChance(d.mechanic, 5, 5), .1f);
    EXPECT_GT(CarrierLargeRockChance(d.mechanic, 15, 5), CarrierLargeRockChance(d.mechanic, 5, 5));
    EXPECT_FLOAT_EQ(CarrierLargeRockChance(d.mechanic, 100000, 5), .65f);
}
TEST_F(SpecialEnemyTest, SpawnedRockSurvivesDeferredActivationAndRetainsDurability) {
    auto e = enemy("carrier");
    world.progress(.02f);
    const auto id = e.get<SpecialEnemyState>().rock;
    ASSERT_NE(id, 0);
    auto r = world.entity(id);
    ASSERT_TRUE(r.has<ActiveTag>());
    EXPECT_EQ(r.get<AsteroidHazard>().carrierId, e.id());
    r.get_mut<AsteroidHazard>().integrity = 17;
    tick(.3f);
    EXPECT_TRUE(e.get<SpecialEnemyState>().carrying);
    EXPECT_FLOAT_EQ(r.get<AsteroidHazard>().integrity, 17);
    EXPECT_LT(r.get<AsteroidHazard>().lifetime, 20);
}
TEST_F(SpecialEnemyTest, ThrowsAtPointBlankWithoutMinimumRangeAndKeepsNormalDamage) {
    player.set<TransformComponent>({10, 0});
    auto e = enemy("carrier");
    tick(.1f);
    const auto id = e.get<SpecialEnemyState>().rock;
    ASSERT_NE(id, 0);
    auto r = world.entity(id);
    tick(.8f);
    EXPECT_FALSE(e.get<SpecialEnemyState>().carrying);
    EXPECT_EQ(r.get<AsteroidHazard>().carrierId, 0);
    EXPECT_FLOAT_EQ(r.get<AsteroidHazard>().damage, 34); // no special fixed-damage override
    EXPECT_GT(std::hypot(r.get<VelocityComponent>().vx, r.get<VelocityComponent>().vy), 400);
}
TEST_F(SpecialEnemyTest, CarrierIgnoresRocksLyingOnTheMap) {
    auto e = enemy("carrier");
    e.get_mut<SpecialEnemyState>().initialized = true;
    auto r = SpawnAsteroid(world, 35, 0, 0, 0);
    tick(1.5f);
    EXPECT_NE(e.get<SpecialEnemyState>().rock, r.id());
    EXPECT_FALSE(e.get<SpecialEnemyState>().carrying);
    EXPECT_EQ(r.get<AsteroidHazard>().carrierId, 0);
}
TEST_F(SpecialEnemyTest, CarrierDeathDropsRockAndPoolReuseClearsMechanic) {
    auto e = enemy("carrier");
    world.progress(.02f);
    const auto id = e.get<SpecialEnemyState>().rock;
    e.get_mut<HPComponent>().current = 0;
    tick(.04f);
    EXPECT_EQ(world.entity(id).get<AsteroidHazard>().carrierId, 0);
    auto recycled = gPoolManager.acquire(PoolType::Enemy);
    EXPECT_FALSE(recycled.has<SpecialEnemyState>());
}
// The dev-tool Despawn button in direct create/destroy mode destructs a carrier without
// HandleSpecialEnemyDeath, so its rock still names the dead entity on the next step.
TEST_F(SpecialEnemyTest, RockOutlivesCarrierDestroyedWithoutDeathHandling) {
    auto e = enemy("carrier");
    world.progress(.02f);
    const auto id = e.get<SpecialEnemyState>().rock;
    ASSERT_NE(id, 0);
    ASSERT_EQ(world.entity(id).get<AsteroidHazard>().carrierId, e.id());
    e.destruct();
    tick(.04f);
    auto r = world.entity(id);
    ASSERT_TRUE(r.is_alive());
    EXPECT_EQ(r.get<AsteroidHazard>().carrierId, 0);
    EXPECT_FLOAT_EQ(r.get<VelocityComponent>().vx, 0.f);
    EXPECT_FLOAT_EQ(r.get<VelocityComponent>().vy, 0.f);
}
TEST_F(SpecialEnemyTest, OverlappingPoisonDoesNotStackAndAffectsOtherShips) {
    poison();
    poison();
    auto other = enemy("mimic", 500, 0);
    other.get_mut<AIState>().speed = 0;
    auto toxic = enemy("toxic", 500, 0);
    toxic.get_mut<AIState>().speed = 0;
    tick(1);
    EXPECT_NEAR(player.get<HPComponent>().current, 288, .3f);
    EXPECT_NEAR(other.get<HPComponent>().current, gDataRegistry.getEnemy("mimic").hp - 12, .3f);
    EXPECT_FLOAT_EQ(toxic.get<HPComponent>().current, gDataRegistry.getEnemy("toxic").hp);
    EXPECT_FLOAT_EQ(player.get<CooldownSlowEffect>().slowFraction, .2f);
    EXPECT_FALSE(other.has<CooldownSlowEffect>());
    EXPECT_FALSE(toxic.has<CooldownSlowEffect>());
}
TEST_F(SpecialEnemyTest, PoisonWarningIframeAndResetAreRespected) {
    poison(.25f, 1);
    tick(.2f);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 300);
    player.get_mut<DashState>().iframeActive = true;
    tick(.6f);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 300);
    player.get_mut<DashState>().iframeActive = false;
    tick(.4f);
    EXPECT_NEAR(player.get<HPComponent>().current, 297.6f, .4f);
    ResetHazardsForNewRun(world, 99);
    EXPECT_TRUE(world.get<SpecialEnemyWorld>().trails.empty());
    EXPECT_TRUE(world.get<SpecialEnemyWorld>().bombs.empty());
}
TEST_F(SpecialEnemyTest, BomberShotDownLeavesAShortSmallBlast) {
    auto e = enemy("bomber", 500, 0);
    e.get_mut<HPComponent>().current = 0;
    auto other = enemy("mimic", 550, 0);
    other.get_mut<AIState>().speed = 0;
    const auto& t = gDataRegistry.getEnemy("bomber").mechanic;
    tick(.04f);
    ASSERT_EQ(world.get<SpecialEnemyWorld>().bombs.size(), 1);
    EXPECT_NEAR(world.get<SpecialEnemyWorld>().bombs[0].remaining, t.deathFuse, .03f);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 300); // the blast is not instant
    tick(.4f);
    const float smallBlast = t.blastDamage * t.deathDamageMult;
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 300 - smallBlast);
    EXPECT_FLOAT_EQ(other.get<HPComponent>().current, gDataRegistry.getEnemy("mimic").hp - smallBlast);
    tick(1);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 300 - smallBlast); // once only
}
TEST_F(SpecialEnemyTest, BomberWindsUpInPlaceThenLungesAtTheLockedHeadingAndDetonatesOnContact) {
    const auto& t = gDataRegistry.getEnemy("bomber").mechanic;
    auto e = enemy("bomber", 350, 0); // inside lunge range of the player at x=500
    tick(.1f);
    ASSERT_TRUE(e.get<SpecialEnemyState>().armed);
    EXPECT_NEAR(e.get<TransformComponent>().x, 350, .001f);
    EXPECT_GT(e.get<SpecialEnemyState>().lungeX, .99f);
    player.set<TransformComponent>({500, 300}); // moving away must not bend a locked lunge
    tick(t.windup + .05f);
    EXPECT_TRUE(e.get<SpecialEnemyState>().lunging);
    EXPECT_GT(e.get<TransformComponent>().x, 350);
    EXPECT_NEAR(e.get<TransformComponent>().y, 0, 1.f);
    player.set<TransformComponent>({500, 0}); // steps back into the lunge path
    tick(1.5f);
    EXPECT_FALSE(e.has<ActiveTag>());
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 300 - t.blastDamage);
}
TEST_F(SpecialEnemyTest, DashIframesDodgeTheLungeBlast) {
    auto e = enemy("bomber", 350, 0);
    tick(.1f);
    ASSERT_TRUE(e.get<SpecialEnemyState>().armed);
    player.get_mut<DashState>().iframeActive = true;
    tick(2.f);
    EXPECT_FALSE(e.has<ActiveTag>());
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, 300);
}
TEST_F(SpecialEnemyTest, BomberLaysExactlyOneMineAndCannotRelayAfterwards) {
    auto count = [&] {
        int n = 0;
        world.query_builder<const MineHazard>().with<ActiveTag>().build().each([&](const MineHazard& m) {
            if (m.owner == HazardOwner::Enemy)
                ++n;
        });
        return n;
    };
    auto e = enemy("bomber", 250, 0); // within mine range, outside lunge range
    tick(.1f);
    EXPECT_EQ(count(), 1);
    EXPECT_TRUE(e.get<SpecialEnemyState>().minesLaid);
    tick(1.5f);
    EXPECT_EQ(count(), 1);
}
TEST_F(SpecialEnemyTest, ExplosionChainRetainsSecondBombWarning) {
    auto a = enemy("bomber", 500, 0), b = enemy("bomber", 550, 0);
    b.get_mut<AIState>().speed = 0; // keep the second bomb inside the first blast
    b.get_mut<HPComponent>().current = 20;
    player.set<TransformComponent>({1000, 0});
    a.get_mut<HPComponent>().current = 0;
    for (int i = 0; i < 100 && b.has<ActiveTag>(); ++i)
        world.progress(.02f);
    ASSERT_FALSE(b.has<ActiveTag>());
    int pending = 0;
    for (const auto& bomb : world.get<SpecialEnemyWorld>().bombs)
        if (!bomb.exploded) {
            ++pending;
            EXPECT_GT(bomb.remaining, .1f);
        }
    EXPECT_EQ(pending, 1);
}
TEST_F(SpecialEnemyTest, PoisonTrailIsWorldAnchoredAndStationaryShipDoesNotEmit) {
    auto e = enemy("toxic");
    e.get_mut<AIState>().speed = 0;
    tick(.3f);
    EXPECT_TRUE(world.get<SpecialEnemyWorld>().trails.empty());
    e.set<TransformComponent>({30, 0});
    world.progress(.02f);
    ASSERT_FALSE(world.get<SpecialEnemyWorld>().trails.empty());
    const float x = world.get<SpecialEnemyWorld>().trails[0].x1;
    e.set<TransformComponent>({5000, 0});
    world.progress(.02f);
    EXPECT_FLOAT_EQ(world.get<SpecialEnemyWorld>().trails[0].x1, x);
    EXPECT_LT(world.get<SpecialEnemyWorld>().trails.size(), 10);
}
TEST_F(SpecialEnemyTest, PoisonSlowsCooldownsNotMovementAndDoesNotStack) {
    poison();
    poison();
    player.set<VelocityComponent>({100, 0});
    tick(.1f);
    EXPECT_NEAR(player.get<VelocityComponent>().vx, 100, .001f);
    EXPECT_FALSE(player.has<HazardSlowEffect>());
    EXPECT_FLOAT_EQ(player.get<CooldownSlowEffect>().slowFraction, .2f);
    EXPECT_FLOAT_EQ(CooldownTickScale(player), .8f);
    player.set<TransformComponent>({900, 0});
    tick(1.2f);
    EXPECT_FALSE(player.has<CooldownSlowEffect>());
    EXPECT_FLOAT_EQ(CooldownTickScale(player), 1.f);
}
TEST_F(SpecialEnemyTest, PoisonCooldownSlowRampsWithLevelWithinConfiguredBounds) {
    const auto& d = gDataRegistry.getEnemy("toxic");
    EXPECT_FLOAT_EQ(PoisonCooldownSlow(d.mechanic, d.unlockLevel, d.unlockLevel), .10f);
    EXPECT_FLOAT_EQ(PoisonCooldownSlow(d.mechanic, 100000, d.unlockLevel), .30f);
    EXPECT_GT(PoisonCooldownSlow(d.mechanic, d.unlockLevel + 10, d.unlockLevel), .10f);
}
TEST_F(SpecialEnemyTest, DashCleansesDebuffsAndBlocksNewOnes) {
    player.set<HazardSlowEffect>({2, .5f}).set<CooldownSlowEffect>({2, .2f});
    ClearDebuffs(player);
    EXPECT_FALSE(player.has<HazardSlowEffect>());
    EXPECT_FALSE(player.has<CooldownSlowEffect>());
    EXPECT_FALSE(IsDebuffImmune(player));
    player.get_mut<DashState>().debuffGraceTimer = .3f;
    ApplyHazardSlow(player, 1, .5f);
    ApplyCooldownSlow(player, 1, .2f);
    EXPECT_FALSE(player.has<HazardSlowEffect>());
    EXPECT_FALSE(player.has<CooldownSlowEffect>());
    player.get_mut<DashState>().debuffGraceTimer = 0;
    ApplyHazardSlow(player, 1, .5f);
    EXPECT_TRUE(player.has<HazardSlowEffect>());
}
TEST_F(SpecialEnemyTest, HostileMinesNoLongerSlow) {
    auto mine = SpawnBossMine(world, {}, 500, 0, 0, 0);
    world.progress(.02f);
    ASSERT_TRUE(mine.is_valid());
    mine.get_mut<MineHazard>().effectPending = true;
    tick(.1f);
    EXPECT_FALSE(player.has<HazardSlowEffect>());
}
TEST_F(SpecialEnemyTest, PauseFreezesPoisonAndBombFuse) {
    poison();
    auto e = enemy("bomber", 500, 0);
    tick(.1f);
    const float timer = e.get<SpecialEnemyState>().timer;
    const float age = world.get<SpecialEnemyWorld>().trails[0].age;
    const float hp = player.get<HPComponent>().current;
    world.set_time_scale(0);
    tick(1);
    EXPECT_FLOAT_EQ(e.get<SpecialEnemyState>().timer, timer);
    EXPECT_FLOAT_EQ(world.get<SpecialEnemyWorld>().trails[0].age, age);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().current, hp);
}

// --- Sonic shooter ---------------------------------------------------------
TEST_F(SpecialEnemyTest, SonicIsTheRarestAndLatestUnlockedEnemy) {
    const auto& sonic = gDataRegistry.getEnemy("sonic");
    ASSERT_EQ(sonic.mechanic.kind, EnemyMechanic::Sonic);
    for (const auto& [id, d] : gDataRegistry.getAllEnemies()) {
        if (id == "sonic" || id == "boss" || id == "collector")
            continue;
        EXPECT_GT(sonic.unlockLevel, d.unlockLevel) << id;
        EXPECT_LT(sonic.baseWeight, d.baseWeight) << id;
    }
}
TEST_F(SpecialEnemyTest, SonicRampsStrengthAndShooterCapWithLevel) {
    const auto& d = gDataRegistry.getEnemy("sonic");
    const auto& t = d.mechanic;
    EXPECT_FLOAT_EQ(SonicWaveSlow(t, d.unlockLevel, d.unlockLevel), .2f);
    EXPECT_FLOAT_EQ(SonicWaveSlow(t, 100000, d.unlockLevel), .4f);
    EXPECT_FLOAT_EQ(SonicWaveLifetime(t, d.unlockLevel, d.unlockLevel), 2.f);
    EXPECT_FLOAT_EQ(SonicWaveLifetime(t, 100000, d.unlockLevel), 3.2f);
    EXPECT_EQ(SonicActiveCap(t, d.unlockLevel, d.unlockLevel), 2);
    EXPECT_EQ(SonicActiveCap(t, 100000, d.unlockLevel), 3);
}
TEST_F(SpecialEnemyTest, SpecialEnemyMechanicsRampWithThreatLevel) {
    const auto& carrier = gDataRegistry.getEnemy("carrier");
    EXPECT_FLOAT_EQ(CarrierThrowRange(carrier.mechanic, carrier.unlockLevel, carrier.unlockLevel), carrier.mechanic.throwRange);
    EXPECT_GT(CarrierThrowRange(carrier.mechanic, 30, carrier.unlockLevel), carrier.mechanic.throwRange);
    EXPECT_LT(CarrierWindup(carrier.mechanic, 30, carrier.unlockLevel), carrier.mechanic.windup);
    EXPECT_LT(CarrierThrowCooldown(carrier.mechanic, 30, carrier.unlockLevel), carrier.mechanic.throwCooldown);
    EXPECT_GT(CarrierThrowSpeed(carrier.mechanic, 30, carrier.unlockLevel), carrier.mechanic.throwSpeed);

    const auto& bomber = gDataRegistry.getEnemy("bomber");
    EXPECT_FLOAT_EQ(BomberBlastRadius(bomber.mechanic, bomber.unlockLevel, bomber.unlockLevel), bomber.mechanic.blastRadius);
    EXPECT_GT(BomberBlastRadius(bomber.mechanic, 30, bomber.unlockLevel), bomber.mechanic.blastRadius);
    EXPECT_GT(BomberLungeRange(bomber.mechanic, 30, bomber.unlockLevel), bomber.mechanic.lungeRange);
    EXPECT_GT(BomberLungeSpeed(bomber.mechanic, 30, bomber.unlockLevel), bomber.mechanic.lungeSpeed);
    EXPECT_LT(BomberWindup(bomber.mechanic, 30, bomber.unlockLevel), bomber.mechanic.windup);

    const auto& toxic = gDataRegistry.getEnemy("toxic");
    EXPECT_FLOAT_EQ(PoisonTrailLifetime(toxic.mechanic, toxic.unlockLevel, toxic.unlockLevel), toxic.mechanic.trailLifetime);
    EXPECT_GT(PoisonTrailLifetime(toxic.mechanic, 30, toxic.unlockLevel), toxic.mechanic.trailLifetime);
    EXPECT_GT(PoisonTrailWidth(toxic.mechanic, 30, toxic.unlockLevel), toxic.mechanic.trailWidth);
    EXPECT_GT(PoisonCooldownSlowSeconds(toxic.mechanic, 30, toxic.unlockLevel), toxic.mechanic.poisonCdSlowSeconds);

    const auto& sonic = gDataRegistry.getEnemy("sonic");
    EXPECT_FLOAT_EQ(SonicWaveSpeed(sonic.mechanic, sonic.unlockLevel, sonic.unlockLevel), sonic.mechanic.sonicSpeed);
    EXPECT_GT(SonicWaveSpeed(sonic.mechanic, 30, sonic.unlockLevel), sonic.mechanic.sonicSpeed);
    EXPECT_GT(SonicWaveHalfAngle(sonic.mechanic, 30, sonic.unlockLevel), sonic.mechanic.sonicHalfAngle);
    EXPECT_GT(SonicWaveSlowSeconds(sonic.mechanic, 30, sonic.unlockLevel), sonic.mechanic.sonicSlowSeconds);
}
TEST_F(SpecialEnemyTest, SonicParksFiresThreeWavesThenChasesAgain) {
    auto e = enemy("sonic", 0, 0);
    const auto& t = gDataRegistry.getEnemy("sonic").mechanic;
    tick(t.sonicCooldowns[0] + .1f);
    EXPECT_TRUE(e.get<SpecialEnemyState>().stopped);
    EXPECT_EQ(e.get<SpecialEnemyState>().shotsFired, 1);
    ASSERT_EQ(world.get<SpecialEnemyWorld>().waves.size(), 1u);
    EXPECT_NEAR(world.get<SpecialEnemyWorld>().waves[0].dirX, 1.f, .001f);
    EXPECT_FLOAT_EQ(e.get<VelocityComponent>().vx, 0);
    tick(30);
    EXPECT_EQ(e.get<SpecialEnemyState>().shotsFired, 3);
    tick(.5f);
    EXPECT_EQ(e.get<SpecialEnemyState>().shotsFired, 3);
    EXPECT_GT(e.get<TransformComponent>().x, 0.f);
}
TEST_F(SpecialEnemyTest, SonicWaveSlowsPlayerAndEnemiesInConeStrongerNearTheSource) {
    auto& state = world.ensure<SpecialEnemyWorld>();
    SonicWave w{};
    w.x = 0;
    w.y = 0;
    w.dirX = 1;
    w.dirY = 0;
    w.halfAngle = .52f;
    w.speed = 600;
    w.lifetime = 2;
    w.slow = .4f;
    w.slowSeconds = 1.5f;
    w.falloff = .5f;
    state.waves.push_back(w);
    auto near = enemy("mimic", 100, 0);
    near.get_mut<AIState>().speed = 0;
    auto outside = enemy("mimic", 100, 300);
    outside.get_mut<AIState>().speed = 0;
    auto boss = enemy("mimic", 150, 0);
    boss.get_mut<AIState>().speed = 0;
    boss.add<BossTag>();
    auto other = enemy("sonic", 200, 0);
    other.get_mut<AIState>().speed = 0;
    player.set<TransformComponent>({600, 0});
    tick(1.2f);
    ASSERT_TRUE(near.has<HazardSlowEffect>());
    ASSERT_TRUE(player.has<HazardSlowEffect>());
    const float nearMult = near.get<HazardSlowEffect>().multiplier, farMult = player.get<HazardSlowEffect>().multiplier;
    EXPECT_LT(nearMult, farMult);
    EXPECT_NEAR(nearMult, 1.f - .4f * (1.f - .5f * 100.f / 1200.f), .01f);
    EXPECT_NEAR(farMult, 1.f - .4f * (1.f - .5f * 600.f / 1200.f), .01f);
    EXPECT_FALSE(outside.has<HazardSlowEffect>());
    EXPECT_FALSE(boss.has<HazardSlowEffect>());
    EXPECT_FALSE(other.has<HazardSlowEffect>());
}
TEST_F(SpecialEnemyTest, SonicWaveMissesADashingShipAndSweepsOnlyOnce) {
    auto& state = world.ensure<SpecialEnemyWorld>();
    SonicWave w{};
    w.x = 0;
    w.y = 0;
    w.dirX = 1;
    w.dirY = 0;
    w.halfAngle = .52f;
    w.speed = 600;
    w.lifetime = 2;
    w.slow = .4f;
    w.slowSeconds = .2f;
    w.falloff = .5f;
    state.waves.push_back(w);
    player.set<TransformComponent>({300, 0}).get_mut<DashState>().iframeActive = true;
    tick(1.0f);
    EXPECT_FALSE(player.has<HazardSlowEffect>());
    player.get_mut<DashState>().iframeActive = false;
    tick(.3f);
    EXPECT_FALSE(player.has<HazardSlowEffect>()); // already swept: no second chance
}

TEST_F(SpecialEnemyTest, SuppressionCancelsBomberWindupAndKeepsItChasingUntilItEnds) {
    auto e = enemy("bomber", 350, 0); // inside lunge range of the player at x=500
    tick(.1f);
    ASSERT_TRUE(e.get<SpecialEnemyState>().armed);
    world.ensure<ActiveAbilityEffects>().suppressRemaining = 5.f;
    BeginSuppression(world, 0.f, 0.f);
    tick(1.f);
    EXPECT_FALSE(e.get<SpecialEnemyState>().armed);
    EXPECT_FALSE(e.get<SpecialEnemyState>().lunging);
    EXPECT_GT(e.get<TransformComponent>().x, 350); // moves again, no explosion
    EXPECT_TRUE(e.has<ActiveTag>());
    world.ensure<ActiveAbilityEffects>().suppressRemaining = 0.f;
    e.set<TransformComponent>({440, 0});
    tick(.1f);
    EXPECT_TRUE(e.get<SpecialEnemyState>().armed); // skill is back
}

TEST_F(SpecialEnemyTest, SuppressionStopsGammaShotsAndToxicTrails) {
    world.ensure<ActiveAbilityEffects>().suppressRemaining = 5.f;
    auto gamma = enemy("gamma", 300, 0);
    {
        const auto& d = gDataRegistry.getEnemy("gamma");
        auto& ai = gamma.get_mut<AIState>();
        ai.attackRange = d.attackRange;
        ai.fireCooldown = d.fireCooldown;
        ai.fireTelegraphTime = 0;
        ai.fireBulletSpeed = d.fireBulletSpeed;
        ai.fireBulletRadius = d.fireBulletRadius;
        ai.fireBulletDamage = d.fireBulletDamage;
        ai.fireBulletLifetime = d.fireBulletLifetime;
        ai.fireTimer = 0;
    }
    auto toxic = enemy("toxic", -200, 0);
    BeginSuppression(world, 0.f, 0.f);
    auto bullets = [&] {
        int n = 0;
        world.query_builder<>().with<EnemyBulletTag>().with<ActiveTag>().build().each([&](flecs::entity) { ++n; });
        return n;
    };
    tick(1.5f);
    EXPECT_EQ(bullets(), 0);
    EXPECT_TRUE(world.get<SpecialEnemyWorld>().trails.empty());
    EXPECT_GT(toxic.get<TransformComponent>().x, -200); // still chases
    world.ensure<ActiveAbilityEffects>().suppressRemaining = 0.f;
    tick(.1f);
    EXPECT_LT(world.get<SpecialEnemyWorld>().trails.size(), 10); // no trail across the gap
    EXPECT_GT(bullets(), 0);                                     // Gamma shoots again
}

TEST_F(SpecialEnemyTest, TimeFreezeStopsTheWorldButNotShotsAndThawResumesIt) {
    auto e = enemy("mimic", 0, 0);
    tick(.1f);
    const float moved = e.get<TransformComponent>().x;
    ASSERT_GT(moved, 0);
    world.ensure<SpecialEnemyWorld>().bombs.push_back({100, 0, 2.f, 2.f, 50.f, 10.f});
    auto shot =
        world.entity().add<BulletTag>().add<ActiveTag>().set<TransformComponent>({0, 100}).set<VelocityComponent>(
            {100, 0});
    world.ensure<ActiveAbilityEffects>().freezeRemaining = 5.f;
    tick(.5f);
    EXPECT_FLOAT_EQ(e.get<TransformComponent>().x, moved);
    EXPECT_FLOAT_EQ(world.get<SpecialEnemyWorld>().bombs[0].remaining, 2.f);
    EXPECT_NEAR(shot.get<TransformComponent>().x, 50.f, 1.f);
    world.ensure<ActiveAbilityEffects>().freezeRemaining = 0.f;
    tick(.1f);
    EXPECT_GT(e.get<TransformComponent>().x, moved);
    EXPECT_LT(world.get<SpecialEnemyWorld>().bombs[0].remaining, 2.f);
}

TEST_F(SpecialEnemyTest, BlackHolesDoNotPullEachOther) {
    auto bh1 = hazard_detail::spawnBlackHoleInternal(world, 0.f, 0.f);
    auto bh2 = hazard_detail::spawnBlackHoleInternal(world, 100.f, 0.f);
    ASSERT_TRUE(bh1.is_valid());
    ASSERT_TRUE(bh2.is_valid());

    PlayerBlackHoleSpec spec;
    spec.damage = 100.f;
    spec.sizeScale = 1.f;
    auto playerBh = SpawnPlayerBlackHole(world, 50.f, 50.f, spec);
    ASSERT_TRUE(playerBh.is_valid());

    const float initialX1 = bh1.get<TransformComponent>().x;
    const float initialX2 = bh2.get<TransformComponent>().x;
    const float initialPlayerX = playerBh.get<TransformComponent>().x;
    const float initialPlayerY = playerBh.get<TransformComponent>().y;

    for (int i = 0; i < 15; ++i) {
        tick(0.016f);
    }

    EXPECT_FLOAT_EQ(bh1.get<TransformComponent>().x, initialX1);
    EXPECT_FLOAT_EQ(bh1.get<TransformComponent>().y, 0.f);
    EXPECT_FLOAT_EQ(bh2.get<TransformComponent>().x, initialX2);
    EXPECT_FLOAT_EQ(bh2.get<TransformComponent>().y, 0.f);
    EXPECT_FLOAT_EQ(playerBh.get<TransformComponent>().x, initialPlayerX);
    EXPECT_FLOAT_EQ(playerBh.get<TransformComponent>().y, initialPlayerY);

    EXPECT_FLOAT_EQ(bh1.get<VelocityComponent>().vx, 0.f);
    EXPECT_FLOAT_EQ(bh1.get<VelocityComponent>().vy, 0.f);
    EXPECT_FLOAT_EQ(bh2.get<VelocityComponent>().vx, 0.f);
    EXPECT_FLOAT_EQ(bh2.get<VelocityComponent>().vy, 0.f);
    EXPECT_FLOAT_EQ(playerBh.get<VelocityComponent>().vx, 0.f);
    EXPECT_FLOAT_EQ(playerBh.get<VelocityComponent>().vy, 0.f);
}
