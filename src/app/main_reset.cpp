#include "main_reset.hpp"
#include "render/background_renderer.hpp"
#include "core/pool_manager.hpp"
#include "core/spawn_director.hpp"
#include "components/ability_effects.hpp"
#include "components/boss_abilities.hpp"
#include "components/audio.hpp"
#include <chrono>
#include <vector>

#include <iostream>

#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/input.hpp"
#include "components/player_ship.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/vfx.hpp"
#include "data/data_registry.hpp"
#include "progression/progression_service.hpp"
#include "render/camera_state.hpp"
#include "render/render_helpers.hpp"
#include "render/screen_fade.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/bullet_factory.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/combat_system.hpp"
#include "systems/vfx_system.hpp"
#include "systems/audio_system.hpp"
#include "systems/boss_ability_system.hpp"
#include "systems/hazard_system.hpp"
#include "systems/upgrade_hud_system.hpp"
#include "systems/weapon_system.hpp"
#include "ui/raylib_hud.hpp"

void ResetGameplayRngForNewRun() {
    uint64_t seed = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    if (seed == 0)
        seed = UINT64_C(0xA0761D6478BD642F);
    ResetCombatSystemState(seed ^ UINT64_C(0xE7037ED1A0B428DB));
    ResetBulletHitSystemState(seed ^ UINT64_C(0x8EBC6AF09C88C6E3));
    ResetBulletFactoryState(seed ^ UINT64_C(0x5A17D3C0B91E44F7));
    ResetBossAbilitySystemState(seed ^ UINT64_C(0x589965CC75374CC3));
    ResetUpgradeRNG(seed ^ UINT64_C(0x1D8E4E27C47D124F));
}

void ClearMapState(flecs::world& world) {
    std::vector<flecs::entity> toRelease;

    // Hazard entities carry owner/motion/attribution state that must be removed
    // before pooled entities are reused for the next run.
    ResetHazardsForNewRun(world);

    // 2. Enemies -> pool. The boss also carries EnemyTag+ActiveTag but is a direct
    //    (non-pooled) entity, so it is excluded here (without<BossTag>) and torn
    //    down via destruct below; releasing it to the enemy pool would corrupt
    //    the free list.
    world.query_builder<>().with<EnemyTag>().with<ActiveTag>().without<BossTag>().build().each(
        [&](flecs::entity e) { toRelease.push_back(e); });
    for (auto e : toRelease)
        gPoolManager.release(e, PoolType::Enemy);

    // 3. Bullets -> pool (this also sweeps decoy bullets). Spray/corruption
    //    bullets carry EnemyBulletTag instead of BulletTag, so reclaim both sets.
    toRelease.clear();
    world.query_builder<>().with<BulletTag>().with<ActiveTag>().build().each(
        [&](flecs::entity e) { toRelease.push_back(e); });
    for (auto e : toRelease)
        gPoolManager.release(e, PoolType::Bullet);
    toRelease.clear();
    world.query_builder<>().with<EnemyBulletTag>().with<ActiveTag>().build().each(
        [&](flecs::entity e) { toRelease.push_back(e); });
    for (auto e : toRelease)
        gPoolManager.release(e, PoolType::Bullet);

    // 4. Gems -> pool.
    toRelease.clear();
    world.query_builder<GemData>().with<ActiveTag>().build().each(
        [&](flecs::entity e, GemData&) { toRelease.push_back(e); });
    for (auto e : toRelease)
        gPoolManager.release(e, PoolType::Gem);

    // 5. Floating damage text -> its pool. It is transient presentation state
    //    and must not survive a run restart. ResetVFXSystemState clears the sprite cues.
    toRelease.clear();
    world.query_builder<DamageTextData>().with<ActiveTag>().build().each(
        [&](flecs::entity e, DamageTextData&) { toRelease.push_back(e); });
    for (auto e : toRelease)
        gPoolManager.release(e, PoolType::DamageText);

    // 6. Health pickups + magnet boosts -> pool.
    toRelease.clear();
    world.query_builder<>().with<HealthPickupTag>().with<ActiveTag>().build().each(
        [&](flecs::entity e) { toRelease.push_back(e); });
    for (auto e : toRelease)
        gPoolManager.release(e, PoolType::HealthPickup);
    toRelease.clear();
    world.query_builder<>().with<MagnetBoostTag>().with<ActiveTag>().build().each(
        [&](flecs::entity e) { toRelease.push_back(e); });
    for (auto e : toRelease)
        gPoolManager.release(e, PoolType::MagnetBoost);

    // 7. Weapon entities (direct -> destruct).
    toRelease.clear();
    world.query_builder<>().with<WeaponEntityTag>().with<ActiveTag>().build().each(
        [&](flecs::entity e) { toRelease.push_back(e); });
    for (auto e : toRelease)
        e.destruct();

    // 8. Direct transient entities -> destruct. Explosion rings are not pooled,
    //    so leaving them alive would carry old-run VFX into the next run.
    //    Boss is also direct/non-pooled. DecoyEntityTag is retained as a
    //    defensive catch for any direct decoy entity introduced later.
    toRelease.clear();
    world.query_builder<>().with<ActiveTag>().build().each([&](flecs::entity e) {
        if (e.has<ExplosionFxTag>() || e.has<DecoyEntityTag>() || e.has<BossTag>()) {
            toRelease.push_back(e);
        }
    });
    for (auto e : toRelease)
        e.destruct();

    // 9. Reset SpawnDirector.
    gSpawnDirector.reset();
}

void ResetGameForNewRun(flecs::world& world) {
    RollBackdropVariant();
    std::cout << "[main] Resetting game for new run...\n";

    // 1. Reset player stats
    flecs::entity player = world.lookup("Player");
    if (!player.is_alive()) {
        world.query_builder<>().with<PlayerTag>().build().each([&](flecs::entity e) {
            player = e;
        });
    }

    if (player.is_alive()) {
        const auto& playerData = gDataRegistry.getPlayer();
        auto* shipSelection = player.try_get_mut<PlayerShipSelection>();
        if (shipSelection)
            shipSelection->id = NormalizePlayerShipId(shipSelection->id);
        const PlayerShipId shipId = shipSelection ? shipSelection->id : PlayerShipId::Vanguard;
        const PlayerShipDefinition& ship = GetPlayerShipDefinition(shipId);

        if (auto* hp = player.try_get_mut<HPComponent>()) {
            hp->current = ship.baseHp;
            hp->max = ship.baseHp;
        }

        if (auto* t = player.try_get_mut<TransformComponent>()) {
            t->x = 0.f;
            t->y = 0.f;
        }

        if (auto* v = player.try_get_mut<VelocityComponent>()) {
            v->vx = 0.f;
            v->vy = 0.f;
        }

        player.set<InputComponent>({});

        if (auto* render = player.try_get_mut<RenderComponent>()) {
            render->a = 255;
            render->r = ship.tintR;
            render->g = ship.tintG;
            render->b = ship.tintB;
        }

        player.set<PlayerAbilityState>({});
        player.set<GameStats>({});

        UpgradeHUDState hud{};
        hud.nextThresholdXP = calcUpgradeThresholdPower(1, playerData.levelXpBase, playerData.levelXpExponent);
        player.set<UpgradeHUDState>(hud);

        player.set<PlayerUpgrades>({});

        PlayerWeapons weapons{};
        GiveWeapon(weapons, ship.starterWeaponDefId);
        player.set<PlayerWeapons>(weapons);
        player.set<WeaponQueueState>({});

        player.set<DashState>(DashState{ship.dashSpeed,
                                        ship.dashDuration,
                                        ship.dashCooldown,
                                        ship.iframeDuration,
                                        0.f,
                                        0.f,
                                        0.f,
                                        0.f,
                                        -1.f,
                                        false,
                                        false});

        if (auto* magnet = player.try_get_mut<MagnetState>()) {
            magnet->radius = playerData.magnetRadius;
        }

        // speed and magnetRadius are rebuilt by refreshWorldFromMeta() below. These two come
        // straight from the data, which a hot reload may have changed since the entity was made.
        if (auto* stats = player.try_get_mut<PlayerStats>()) {
            stats->acceleration = playerData.acceleration;
            stats->drag = playerData.drag;
        }

        if (auto* rs = player.try_get_mut<ResultScreenState>()) {
            rs->active = false;
            rs->restartRequested = false;
            rs->mainMenuRequested = false;
            rs->triggered = false; // re-arm death latch for the new run
            rs->transitionStarted = false;
            rs->postDeathTimer = 0.f;
        }

        if (auto* hit = player.try_get_mut<HitboxComponent>()) {
            hit->radius = ship.hitboxRadius;
        }
    }

    // UpgradeHUDState is now inactive; keep the app-level freeze latch in sync
    // even for dev/reset paths that bypass the normal result-screen flow.
    gUpgradeHUDIsActive = false;
    world.set_time_scale(1.f);
    world.set<ActiveAbilityEffects>({});

    // reset combat contact-damage cadence so it doesn't carry over.
    ResetGameplayRngForNewRun();
    ResetUpgradeBonuses();

    // Reset per-run VFX, RNG, and overlay state so it doesn't carry over.
    ResetVFXSystemState();
    ResetScreenOverlayState();
    ResetPlayerWorldHudState();
    ResetWorldEntityRenderState();
    ResetSpecialEnemyRenderState();
    ResetScreenFade();
    ResetRaylibHudState();

    // 2..9. Tear down the entire MAP state (enemies, bullets, gems,
    // damage text, pickups, weapon entities, direct VFX + boss)
    // and reset the SpawnDirector. Player ship is untouched.
    ClearMapState(world);

    // Reset transient audio queues and voice playback states for the new run.
    ResetAudioSystemState(world);

    // 10. Reset camera to player spawn position
    const auto& camCfg = gDataRegistry.getCamera();
    InitCameraState(camCfg.baseWidth, camCfg.baseHeight, camCfg.followSpeed, camCfg.zoom, 0.f, 0.f);

    // 11. Reset boss incoming state
    gBossIncoming.dismiss();

    // 12. Re-apply persistent meta bonuses/state for the new run.
    gProgressionService.refreshWorldFromMeta(world);

    std::cout << "[main] Game reset complete!\n";
}
