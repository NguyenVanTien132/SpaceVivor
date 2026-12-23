// tests/integration_test.cpp
// Integration tests for the core gameplay flow:
// combat → player death → result snapshot → run reset.
//
// These tests build a minimal world with real ECS systems registered
// and verify that the game's critical state transitions work end-to-end.

#include "gtest/gtest.h"
#include "core/ecs_world.hpp"
#include "core/spatial_hash.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "components/audio.hpp"
#include "systems/combat_system.hpp"
#include "systems/gem_system.hpp"
#include "core/spawn_director.hpp"
#include "progression/tech_tree.hpp"
#include "systems/weapon_rules.hpp"
#include "systems/weapon_system.hpp"
#include "systems/hazard_system.hpp"
#include "components/hazards.hpp"
#include "components/player_ship.hpp"
#include "components/meta_progression.hpp"
#include "core/spawn_director_model.hpp"
#include "components/collector.hpp"
#include "components/boss_abilities.hpp"
#include "systems/collector_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "render/camera_state.hpp"

extern int gStubThreatLevel;

#include <iostream>

TEST(CameraViewport, MaximizedWindowKeepsUniformScale) {
    EXPECT_EQ(CameraRenderWidth(960, 540, 960, 540, true), 960);
    EXPECT_EQ(CameraRenderWidth(1920, 1080, 960, 540, true), 960);
    EXPECT_EQ(CameraRenderWidth(1920, 991, 960, 540, false), 960);
    EXPECT_EQ(CameraRenderWidth(1920, 991, 960, 540, true), 1048);
    EXPECT_EQ(CameraRenderWidth(1920, 993, 960, 540, true), 1048);
    EXPECT_EQ(CameraRenderWidth(3440, 1400, 960, 540, true), 1260);
    EXPECT_EQ(CameraRenderWidth(1920, 0, 960, 540, true), 960);

    CameraState camera{};
    camera.configuredWidth = 960;
    camera.baseHeight = 540;
    camera.baseWidth = 1048;
    for (const int clientHeight : {991, 993}) {
        const Rectangle view = CameraRenderViewport(camera, 1920, clientHeight);
        EXPECT_LT(view.x, 0.f);
        EXPECT_FLOAT_EQ(view.y, 0.f);
        EXPECT_FLOAT_EQ(view.x + view.width * .5f, 960.f);
        EXPECT_FLOAT_EQ(view.height, static_cast<float>(clientHeight));
        EXPECT_FLOAT_EQ(view.width / camera.baseWidth, view.height / camera.baseHeight);
        EXPECT_LT(-view.x / (view.height / camera.baseHeight), 2.f);
    }

    const Rectangle empty = CameraRenderViewport(camera, 1920, 0);
    EXPECT_FLOAT_EQ(empty.width, 0.f);
    EXPECT_FLOAT_EQ(empty.height, 0.f);

    camera.baseWidth = 1260;
    const Rectangle capped = CameraRenderViewport(camera, 3440, 1400);
    EXPECT_GT(capped.x, 0.f);
    EXPECT_FLOAT_EQ(capped.x + capped.width * .5f, 1720.f);
    EXPECT_FLOAT_EQ(capped.height, 1400.f);

    camera.baseWidth = 960;
    const Rectangle frozen = CameraRenderViewport(camera, 1920, 991);
    EXPECT_GT(frozen.x, 0.f);
    EXPECT_FLOAT_EQ(frozen.x + frozen.width * .5f, 960.f);
    EXPECT_FLOAT_EQ(frozen.height, 991.f);

    const Rectangle normal = CameraRenderViewport(camera, 1918, 1080);
    EXPECT_FLOAT_EQ(normal.x, 0.f);
    EXPECT_GT(normal.y, 0.f);
}

// ---- Additional stubs needed only for integration_test linkage ----
// Note: fireWeaponOnKill, EmitAudioEvent, etc. are
// defined in combat_system_tests.cpp (same spacevivor_gtests executable).

// ============================================================
// Helper: create a minimal world with data + spatial hash + pool
// ============================================================
namespace {

struct MinimalWorld {
    flecs::world world;
    DataRegistry dr;
    SpatialHash sh{128.f};

    MinimalWorld() {
        dr.loadAll("data/");
        world.set<DataRegistryRef>({&dr});
        world.set<SpatialHashRef>({&sh});

        // Register all needed components
        world.component<TransformComponent>();
        world.component<VelocityComponent>();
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
        world.component<GemData>();
        world.component<GemTag>();
        world.component<MagnetState>();
        world.component<WeaponQueueState>();
        world.component<HazardTag>();
        world.component<BlackHoleHazard>();
        world.component<HazardKillOutcome>();
        world.component<PlayerStats>();
        world.component<PlayerShipSelection>();
        world.component<RenderComponent>();
        world.component<MetaProgressionData>();
        world.component<BossTag>();
        world.component<BossAbilitySet>();
        world.component<BossCollectorState>();
        world.component<CollectorState>();
        PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(flecs::OnUpdate);
        gPoolManager.init(world);
        world.set<PoolManagerRef>({&gPoolManager});
    }
};

flecs::entity CreatePlayer(flecs::world& world, float hp = 300.f) {
    return world.entity("IntPlayer")
        .add<PlayerTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({400.f, 300.f})
        .set<HitboxComponent>({10.f})
        .set<HPComponent>({hp, hp})
        .set<DashState>({})
        .set<GameStats>({})
        .set<PlayerWeapons>({})
        .set<WeaponQueueState>({})
        .set<ResultScreenState>({})
        .set<ResultSnapshot>([] {
            ResultSnapshot s{};
            s.rewardApplied = true;
            return s;
        }());
}

flecs::entity CreateEnemy(flecs::world& world, float x, float y, float size = 10.f) {
    return world.entity()
        .add<EnemyTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({x, y})
        .set<HitboxComponent>({size})
        .set<HPComponent>({100.f, 100.f});
}

} // namespace

// ============================================================
// Flow: Player starts alive, takes contact damage, survives
// ============================================================

TEST(IntegrationTest, PlayerSurvivesContactDamageWhenHPRemains) {
    MinimalWorld mw;

    // Local phase globals (same exe shares these, so we reassign)
    PhaseCombat = mw.world.entity("PC_Int1").add(flecs::Phase).depends_on(flecs::OnUpdate);
    ResetCombatSystemState();
    RegisterCombatSystem(mw.world);

    auto player = CreatePlayer(mw.world, 300.f);
    // Enemy overlapping the player
    auto enemy = CreateEnemy(mw.world, 405.f, 300.f, 10.f);

    mw.sh.clear();
    mw.sh.insert(enemy.id(), 405.f, 300.f, 10.f);

    // Progress one frame (0.6s > tick_interval=0.5s so damage fires)
    mw.world.progress(0.6f);

    const HPComponent* hp = player.try_get<HPComponent>();
    ASSERT_NE(hp, nullptr);
    EXPECT_LT(hp->current, 300.f) << "Player should have taken some damage";
    EXPECT_GT(hp->current, 0.f) << "Player should still be alive (one tick)";

    const ResultScreenState* rss = player.try_get<ResultScreenState>();
    ASSERT_NE(rss, nullptr);
    EXPECT_FALSE(rss->active) << "Result screen should not be active while player is alive";
}

// ============================================================
// Flow: Player starts at 0 HP → result screen activates
// ============================================================

TEST(IntegrationTest, DeadPlayerArmsResultTransition) {
    MinimalWorld mw;

    PhaseCombat = mw.world.entity("PC_Int2").add(flecs::Phase).depends_on(flecs::OnUpdate);
    ResetCombatSystemState();
    RegisterCombatSystem(mw.world);

    // Player with 0 HP already (pre-killed)
    auto player = CreatePlayer(mw.world, 0.f);

    mw.world.progress(0.016f);

    const ResultScreenState* rss = player.try_get<ResultScreenState>();
    ASSERT_NE(rss, nullptr);
    EXPECT_FALSE(rss->active) << "Result screen waits for drift and fade";
    EXPECT_TRUE(rss->triggered) << "Triggered latch should be set";
}

// ============================================================
// Flow: Result snapshot records correct stats on death
// ============================================================

TEST(IntegrationTest, ResultSnapshotHasCorrectStats) {
    MinimalWorld mw;

    PhaseCombat = mw.world.entity("PC_Int3").add(flecs::Phase).depends_on(flecs::OnUpdate);
    ResetCombatSystemState();
    RegisterCombatSystem(mw.world);

    auto player = CreatePlayer(mw.world, 0.f);
    // Set known game stats
    player.set<GameStats>([] {
        GameStats gs{};
        gs.killCount = 15;
        gs.bossKills = 2;
        gs.gemsCollected = 50;
        gs.survivalTime = 120.f; // 2 minutes
        gs.upgradeCount = 5;
        return gs;
    }());

    mw.world.progress(0.016f);

    const ResultSnapshot* snap = player.try_get<ResultSnapshot>();
    ASSERT_NE(snap, nullptr);
    EXPECT_EQ(snap->kills, 15);
    EXPECT_EQ(snap->bossKills, 2);
    EXPECT_EQ(snap->gems, 50);
    EXPECT_EQ(snap->upgrades, 5);
    EXPECT_GT(snap->earnedEC, 0) << "Surviving 2 minutes should earn some EC";
    EXPECT_FALSE(snap->rewardApplied) << "Reward not yet applied at snapshot time";
}

// ============================================================
// Flow: Death latch fires only once (no double-snapshot)
// ============================================================

TEST(IntegrationTest, DeathLatchFiresOnlyOnce) {
    MinimalWorld mw;

    PhaseCombat = mw.world.entity("PC_Int4").add(flecs::Phase).depends_on(flecs::OnUpdate);
    ResetCombatSystemState();
    RegisterCombatSystem(mw.world);

    auto player = CreatePlayer(mw.world, 0.f);
    player.set<GameStats>([] {
        GameStats gs{};
        gs.killCount = 10;
        return gs;
    }());

    // First frame: snapshot created
    mw.world.progress(0.016f);
    const ResultSnapshot* snap1 = player.try_get<ResultSnapshot>();
    ASSERT_NE(snap1, nullptr);
    int kills1 = snap1->kills;

    // Modify kill count mid-game (simulate what might happen in a bug)
    {
        GameStats gs = player.get<GameStats>();
        gs.killCount = 999;
        player.set<GameStats>(gs);
    }

    // Second frame: latch should prevent a second snapshot
    mw.world.progress(0.016f);
    const ResultSnapshot* snap2 = player.try_get<ResultSnapshot>();
    ASSERT_NE(snap2, nullptr);
    EXPECT_EQ(snap2->kills, kills1) << "Kill count in snapshot should not change after latch fires";
}

// ============================================================
// Flow: Weapon merge works end-to-end
// ============================================================

TEST(IntegrationTest, ThreeCopiesOfSameWeaponMergeToUltimate) {
    // Uses GiveWeaponByDef directly (pure function, no ECS needed)
    PlayerWeapons pw{};

    DataRegistry dr;
    dr.loadAll("data/");

    // Find first base weapon that has an ultimate
    const WeaponDef* firstBaseWeapon = nullptr;
    for (const auto& w : dr.getAllWeapons()) {
        if (w.id >= 0 && w.id < 20 && w.ultimateDefId >= 0) {
            firstBaseWeapon = &w;
            break;
        }
    }
    ASSERT_NE(firstBaseWeapon, nullptr) << "Should have at least one base weapon with ultimate";
    const WeaponDef& wep = *firstBaseWeapon;

    GiveWeaponByDef(pw, wep);               // copy 1
    GiveWeaponByDef(pw, wep);               // copy 2
    bool merged = GiveWeaponByDef(pw, wep); // copy 3

    EXPECT_TRUE(merged) << "Third copy should trigger merge to ultimate";
    EXPECT_EQ(pw.count, 1);
    EXPECT_EQ(pw.slots[0].defId, wep.ultimateDefId);
    EXPECT_TRUE(pw.slots[0].isUltimate);
}

// ============================================================
// Data integrity: balance_config values are sane
// ============================================================

TEST(IntegrationTest, BalanceConfigSanityCheck) {
    DataRegistry dr;
    dr.loadAll("data/");

    const auto& pd = dr.getPlayer();
    EXPECT_GT(pd.hp, 0.f) << "Player HP must be positive";
    EXPECT_GT(pd.speed, 0.f) << "Player speed must be positive";
    EXPECT_GT(pd.dashSpeed, 0.f) << "Dash speed must be positive";
    EXPECT_GT(pd.dashCooldown, 0.f) << "Dash cooldown must be positive";
    EXPECT_GT(pd.dashDuration, 0.f) << "Dash duration must be positive";
    EXPECT_LT(pd.dashDuration, pd.dashCooldown)
        << "Dash duration must be less than cooldown (otherwise infinite dashing)";

    const auto& cd = dr.getContactDamage();
    EXPECT_GT(cd.tickInterval, 0.f) << "Contact damage tick interval must be positive";
    EXPECT_GT(cd.sizeCoeff, 0.f) << "Contact damage size coefficient must be positive";
}

// ============================================================
// Tier 1 Verification: Hazard balance, Asteroid gating & Black Hole
// ============================================================

TEST(IntegrationTest, AsteroidCapGatedByUnlockLevelAndRamps) {
    gDataRegistry.loadAll("data/");
    const auto& hazardCfg = gDataRegistry.getHazards();

    // Threat level 1 -> start_count (3)
    gStubThreatLevel = 1;
    EXPECT_EQ(GetAsteroidCap(), hazardCfg.asteroidStartCount);

    // Threat level 2 -> start_count + count_per_level * 1
    gStubThreatLevel = 2;
    const int expectedRamped2 = hazardCfg.asteroidStartCount + static_cast<int>(hazardCfg.asteroidCountPerLevel * 1.f);
    EXPECT_EQ(GetAsteroidCap(), expectedRamped2);

    // Threat level 5 -> start_count + count_per_level * 4
    gStubThreatLevel = 5;
    const int expectedRamped5 = hazardCfg.asteroidStartCount + static_cast<int>(hazardCfg.asteroidCountPerLevel * 4.f);
    EXPECT_EQ(GetAsteroidCap(), expectedRamped5);

    // Reset threat level back to 1
    gStubThreatLevel = 1;
}

TEST(IntegrationTest, EnvironmentalBlackHoleGrantsRewardsAndTriggersOnKill) {
    MinimalWorld mw;
    RegisterHazardCombatSystem(mw.world);

    // Spawn an enemy with 50 HP within blast radius (e.g. blast radius 200, damage 88)
    auto enemy = mw.world.entity()
        .add<ActiveTag>()
        .add<EnemyTag>()
        .set<TransformComponent>({50.f, 0.f})
        .set<HitboxComponent>({16.f})
        .set<HPComponent>({50.f, 50.f});

    // Spawn an environmental black hole that is ready to explode
    BlackHoleHazard hole{};
    hole.owner = HazardOwner::Environment;
    hole.blastRadius = 200.f;
    hole.blastDamage = 88.f;
    hole.effectPending = true;

    auto holeEntity = mw.world.entity()
        .add<ActiveTag>()
        .add<HazardTag>()
        .set<TransformComponent>({0.f, 0.f})
        .set<BlackHoleHazard>(hole);

    // Progress world to trigger HazardCombatSystem
    mw.world.progress(0.016f);

    // Enemy should take damage from blast
    const auto& hp = enemy.get<HPComponent>();
    EXPECT_LE(hp.current, 0.f);

    // Enemy must have HazardKillOutcome with no death rewards and no stats (assets-test policy)
    ASSERT_TRUE(enemy.has<HazardKillOutcome>());
    const auto& outcome = enemy.get<HazardKillOutcome>();
    EXPECT_FALSE(outcome.grantsPlayerStats);
    EXPECT_FALSE(outcome.grantsDeathRewards);
    EXPECT_FALSE(outcome.triggersOnKillWeapons);
}

// ============================================================
// Tier 2 Verification: Player & 3 Ship Archetypes
// ============================================================

TEST(IntegrationTest, PlayerShipArchetypesHaveDistinctBaseStatsAndPassives) {
    gDataRegistry.loadAll("data/");

    const auto& vDef = GetPlayerShipDefinition(PlayerShipId::Vanguard);
    const auto& lDef = GetPlayerShipDefinition(PlayerShipId::Lancer);
    const auto& dDef = GetPlayerShipDefinition(PlayerShipId::Demolisher);

    // Sanity checks: stats must be positive and passives distinct
    EXPECT_GT(vDef.baseHp, 0.f);
    EXPECT_GT(vDef.baseSpeed, 0.f);
    EXPECT_GT(lDef.baseHp, 0.f);
    EXPECT_GT(lDef.baseSpeed, 0.f);
    EXPECT_GT(dDef.baseHp, 0.f);
    EXPECT_GT(dDef.baseSpeed, 0.f);
    EXPECT_NE(vDef.passiveKind, lDef.passiveKind);
    EXPECT_NE(vDef.passiveKind, dDef.passiveKind);
    EXPECT_NE(lDef.passiveKind, dDef.passiveKind);

    // Runtime archetype switching via SetSelectedPlayerShip
    MinimalWorld mw;
    auto player = mw.world.entity()
        .add<PlayerTag>()
        .add<ActiveTag>()
        .set<PlayerShipSelection>({PlayerShipId::Vanguard})
        .set<HitboxComponent>({vDef.hitboxRadius})
        .set<DashState>({vDef.dashSpeed, vDef.dashDuration, vDef.dashCooldown, vDef.iframeDuration})
        .set<RenderComponent>({28.f, vDef.tintR, vDef.tintG, vDef.tintB, 255})
        .set<HPComponent>({vDef.baseHp, vDef.baseHp})
        .set<PlayerStats>({vDef.baseSpeed, 192.f, 10.f, 4.5f})
        .set<MagnetState>({192.f, true})
        .set<GameStats>({})
        .set<MetaProgressionData>({});

    // Switch to Lancer
    SetSelectedPlayerShip(mw.world, PlayerShipId::Lancer);
    EXPECT_TRUE(player.get<PlayerShipSelection>().id == PlayerShipId::Lancer);
    EXPECT_FLOAT_EQ(player.get<HitboxComponent>().radius, lDef.hitboxRadius);
    EXPECT_FLOAT_EQ(player.get<DashState>().dashCooldown, lDef.dashCooldown);
    EXPECT_FLOAT_EQ(player.get<DashState>().iframeDuration, lDef.iframeDuration);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().max, lDef.baseHp);
    EXPECT_FLOAT_EQ(player.get<PlayerStats>().speed, lDef.baseSpeed);

    // Switch to Demolisher
    SetSelectedPlayerShip(mw.world, PlayerShipId::Demolisher);
    EXPECT_TRUE(player.get<PlayerShipSelection>().id == PlayerShipId::Demolisher);
    EXPECT_FLOAT_EQ(player.get<HitboxComponent>().radius, dDef.hitboxRadius);
    EXPECT_FLOAT_EQ(player.get<DashState>().dashSpeed, dDef.dashSpeed);
    EXPECT_FLOAT_EQ(player.get<DashState>().dashCooldown, dDef.dashCooldown);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().max, dDef.baseHp);
    EXPECT_FLOAT_EQ(player.get<PlayerStats>().speed, dDef.baseSpeed);
}

TEST(IntegrationTest, CollectorDroneSpawnsAtHalfBossHP) {
    gDataRegistry.loadAll("data/");

    MinimalWorld mw;
    RegisterCollectorCombatSystem(mw.world);
    CreatePlayer(mw.world);

    auto boss = mw.world.entity("TestBoss")
        .add<BossTag>()
        .add<EnemyTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({200.f, 200.f})
        .set<HPComponent>({1000.f, 1000.f});

    mw.world.progress(0.016f);
    const auto* stateBefore = boss.try_get<BossCollectorState>();
    EXPECT_TRUE(stateBefore == nullptr || !stateBefore->released);

    // Damage boss to <= 50% HP
    boss.set<HPComponent>({450.f, 1000.f});
    mw.world.progress(0.016f);

    const auto* stateAfter = boss.try_get<BossCollectorState>();
    ASSERT_NE(stateAfter, nullptr);
    EXPECT_TRUE(stateAfter->released);

    int collectorCount = 0;
    mw.world.query_builder<const CollectorState>().with<ActiveTag>().build().each([&](const CollectorState&) {
        ++collectorCount;
    });
    EXPECT_EQ(collectorCount, 1);
}
