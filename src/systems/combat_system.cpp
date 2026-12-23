#include "systems/combat_system.hpp"
#include "systems/special_enemy_system.hpp"
#include "systems/collector_system.hpp"
#include "components/collector.hpp"
#include "systems/weapon_system.hpp" // for SpawnWeaponSet
#include "systems/devtool_state.hpp"
#include "systems/audio_system.hpp"
#include "systems/ability_effects.hpp"
#include "components/vfx.hpp"
#include "systems/vfx_system.hpp"
#include "systems/vfx_cue.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "core/spatial_hash.hpp"
#include "core/xorshift64.hpp" // shared XorShift64 implementation
#include "render/sprite_renderer.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/hazards.hpp"
#include "components/boss_abilities.hpp"
#include "components/bullet_effects.hpp"
#include "components/player_ship.hpp"
#include "components/special_enemies.hpp"
#include "core/spawn_director.hpp"   // gSpawnDirector.threatLevel()
#include "progression/tech_tree.hpp" // gTechTreeBonuses.ecBonusMult
#include "systems/upgrade_bonuses.hpp"
#include "systems/weapon_rules.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace {
float sHeavyKillHitstopCooldown = 0.f;
} // namespace

// Survival-time EC reward formula.
static int calcEarnedEC(float survivalTimeSec, int bossKills, const DataRegistry* dr) {
    const auto& ec = dr->getECFormula();
    const float t = survivalTimeSec / 60.f;
    const float earned = ec.M * ec.w * (1.f - std::pow(1.f - ec.r, t)) + ec.M * t * (1.f - ec.w) / (t + ec.k) +
                         ec.B * static_cast<float>(bossKills);
    return std::max(0, static_cast<int>(std::round(earned)));
}

// XorShift64 used for gem scatter RNG.
static uint64_t s_combatRng = 111222333444555666ULL;
static float rndSym(uint64_t& s) {
    return randF(s) * 2.f - 1.f;
}

// Shatter colour follows the hull family: rust (Beta/Mimic), toxic, violet (Sonic) or steel.
static VfxCueLook shatterToneFor(SpriteType type) {
    switch (type) {
    case SpriteType::Toxic:
        return VfxCueLook::ShatterToxic;
    case SpriteType::Sonic:
        return VfxCueLook::ShatterViolet;
    case SpriteType::Beta:
    case SpriteType::Mimic:
    case SpriteType::Bomber:
        return VfxCueLook::ShatterRust;
    default:
        return VfxCueLook::ShatterSteel;
    }
}

// Gem visual config per tier.
struct GemVisual {
    float size;
    SpriteType sprite;
};
static GemVisual gemVisual(int tier, const DataRegistry* dr) {
    int t = (tier >= 1 && tier <= 3) ? tier : 3;
    const auto& gv = dr->getGemVisuals();
    const auto& scr = (t == 1) ? gv.t1 : (t == 2) ? gv.t2 : gv.t3;
    SpriteType st = (t == 1) ? SpriteType::GemT1 : (t == 2) ? SpriteType::GemT2 : SpriteType::GemT3;
    return {scr.size, st};
}

// Pick a gem tier from per-enemy T1/T2/T3 weights, with threat level shifting
// weight toward higher tiers (shift in percentage points per level above 1).
static int tierFromWeights(const GemDropWeights& w, int threatLevel, float shiftPerLevel) {
    float w1 = w.w1, w2 = w.w2, w3 = w.w3;
    float shift = shiftPerLevel * static_cast<float>(threatLevel - 1);
    if (shift > 0.f) {
        float s1 = std::min(w1, shift); // T1 -> T2
        float s2 = std::min(w2, shift); // T2 -> T3 (from original w2)
        w1 = w1 - s1;
        w2 = w2 + s1 - s2;
        w3 = w3 + s2;
    }
    float total = w1 + w2 + w3;
    if (total <= 0.f)
        return 1;
    float roll = randF(s_combatRng) * total;
    if (roll < w1)
        return 1;
    if (roll < w1 + w2)
        return 2;
    return 3;
}

// Drop one gem at (x, y) for the given tier
static bool spawnGem(float x, float y, int tier, PoolManager* pm, const DataRegistry* dr) {
    auto gem = pm->acquire(PoolType::Gem);
    if (!gem.is_valid())
        return false; // gem pool exhausted
    const GemTierData& gt = dr->getGemTier(tier);
    const GemVisual& gv = gemVisual(tier, dr);

    // Random scatter so gems don't stack exactly
    const auto& gvReg = dr->getGemVisuals();
    float ox = rndSym(s_combatRng) * gvReg.scatter;
    float oy = rndSym(s_combatRng) * gvReg.scatter;

    gem.add<ActiveTag>()
        .set<TransformComponent>({x + ox, y + oy})
        .set<VelocityComponent>({})
        .set<HitboxComponent>({gt.hitboxRadius})
        .set<GemData>({tier, gt.experience, gt.lifetime})
        .set<RenderComponent>({gv.size, 255, 255, 255, 255})
        .set<SpriteComponent>({(uint8_t)gv.sprite});
    return true;
}

// CombatSystem registration.

// contact-damage cadence accumulator. File-scope so ResetGameForNewRun can
// zero it between runs (was a lambda-local static that leaked timing across restarts).
static float sContactTick = 0.f;

void ResetCombatSystemState(uint64_t seed) {
    sContactTick = 0.f;
    sHeavyKillHitstopCooldown = 0.f;
    // Tests can pass a fixed seed; the application passes a fresh run seed.
    s_combatRng = seed ? seed : 111222333444555666ULL;
    // also reset weapon-system run-scoped state (group-id + RNGs). That
    // state is owned by weapon_system.cpp; reset it via its own entry point.
    ResetWeaponSystemState(seed ? seed ^ UINT64_C(0x9E3779B97F4A7C15) : UINT64_C(0xDEADBEEFCAFE1234));
}

void RegisterCombatSystem(flecs::world& world) {
    // Queries built once.
    // Player query includes DashState for invulnerability and lethal-contact checks.
    flecs::query<const TransformComponent, const HitboxComponent, HPComponent, DashState, GameStats> qPlayer =
        world.query_builder<const TransformComponent, const HitboxComponent, HPComponent, DashState, GameStats>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    // Death detection: any active non-player entity with HPComponent
    // We add tag filter for validation.
    flecs::query<HPComponent> qHPAll =
        world.query_builder<HPComponent>().with<ActiveTag>().without<PlayerTag>().build();

    // Dead normal enemies (excluding Boss) that need gem drop + pool release
    flecs::query<const TransformComponent, const HitboxComponent> qDead =
        world.query_builder<const TransformComponent, const HitboxComponent>()
            .with<EnemyTag>()
            .with<ActiveTag>()
            .with<DeadTag>()
            .without<BossTag>() // Boss handled separately; drops weapons.
            .build();

    // Dead boss entities drop a weapon set instead of gems.
    flecs::query<const TransformComponent> qDeadBoss = world.query_builder<const TransformComponent>()
                                                           .with<EnemyTag>()
                                                           .with<BossTag>()
                                                           .with<ActiveTag>()
                                                           .with<DeadTag>()
                                                           .build();

    // Query player weapons for Seed Gun on-kill effects.
    flecs::query<const PlayerWeapons> qPlayerWeapons =
        world.query_builder<const PlayerWeapons>().with<PlayerTag>().with<ActiveTag>().build();

    // Piercing bullets in flight, which remember the ids of the enemies they have hit.
    flecs::query<PierceData> qPiercingBullets =
        world.query_builder<PierceData>().with<BulletTag>().with<ActiveTag>().build();

    world.system("CombatSystem")
        .kind(PhaseCombat)
        .run([&world, qPlayer, qHPAll, qDead, qDeadBoss, qPlayerWeapons, qPiercingBullets,
              nearby = std::make_shared<std::vector<flecs::entity_t>>()](flecs::iter& it) {
            float dt = it.delta_time();

            // Retrieve singletons/resources from the Flecs world
            SpatialHash* sh = &gSpatialHash;
            if (world.has<SpatialHashRef>()) {
                sh = world.get<SpatialHashRef>().ptr;
            }

            PoolManager* pm = &gPoolManager;
            if (world.has<PoolManagerRef>()) {
                pm = world.get<PoolManagerRef>().ptr;
            }

            const DataRegistry* dr = &gDataRegistry;
            if (world.has<DataRegistryRef>()) {
                dr = world.get<DataRegistryRef>().ptr;
            }

            // Per-system state.
            sHeavyKillHitstopCooldown = std::max(0.f, sHeavyKillHitstopCooldown - dt);
            sContactTick += dt;
            bool applyContactDamage = sContactTick >= dr->getContactDamage().tickInterval;
            if (applyContactDamage)
                sContactTick -= dr->getContactDamage().tickInterval;

            // Gather player state.
            float px = 0, py = 0, phbR = 10.f;

            // Update shared upgrade state read by BulletHitSystem later this frame.
            qPlayerWeapons.each([](const PlayerWeapons& pw) { gPlayerWeaponCount = CountWeaponCards(pw); });

            qPlayer.each([&](flecs::entity pe, const TransformComponent& pt, const HitboxComponent& phb,
                             HPComponent& php, DashState& pDash, GameStats& stats) {
                px = pt.x;
                py = pt.y;
                phbR = EffectivePlayerHitboxRadius(phb.radius);
                gPlayerHPFrac = (php.max > 0.f) ? php.current / php.max : 1.f;
                gPlayerX = pt.x;
                gPlayerY = pt.y;
                // The passive follows the flown ship, so menu changes, run
                // resets and test setups all stay in sync without extra hooks.
                if (const PlayerShipSelection* selection = pe.try_get<PlayerShipSelection>())
                    SetActiveShipPassive(NormalizePlayerShipId(selection->id));

                // Survival time
                if (!IsTimeFrozen(world))
                    stats.survivalTime += dt;

                // Contact damage tick: find enemies overlapping the player.
                // Dash i-frames grant contact invulnerability (same rule as
                // boss spray damage in boss_ability_system.cpp).
                if (!gDevToolPlayerInvincible && applyContactDamage && php.current > 0.f && !pDash.iframeActive) {
                    nearby->clear();
                    sh->query(px, py, phbR + dr->getContactDamage().queryRadiusExtra, *nearby);

                    for (flecs::entity_t id : *nearby) {
                        if (id == pe.id())
                            continue;
                        flecs::entity nb = pe.world().entity(id);
                        if (!nb.is_alive() || !nb.has<EnemyTag>() || !nb.has<ActiveTag>())
                            continue;

                        const TransformComponent* et = nb.try_get<TransformComponent>();
                        const HitboxComponent* eh = nb.try_get<HitboxComponent>();
                        if (!et || !eh)
                            continue;
                        // Killed earlier this step: ActiveTag stays until the death pass below releases it.
                        if (const HPComponent* ehp = nb.try_get<HPComponent>(); ehp && ehp->current <= 0.f)
                            continue;

                        float dx = px - et->x, dy = py - et->y;
                        float distSq = dx * dx + dy * dy;
                        float minR = phbR + eh->radius;
                        if (distSq < minR * minR) {
                            // Contact damage scales with enemy radius on each tick.
                            float dmg = dr->getContactDamage().sizeCoeff * eh->radius;
                            if (const ContactDamageScale* scale = nb.try_get<ContactDamageScale>()) {
                                dmg *= std::max(0.f, scale->multiplier);
                            }
                            php.current -= dmg;
                            SpawnDamageText(px, py, dmg, dr->getVFX().playerDmgTextR, dr->getVFX().playerDmgTextG,
                                            dr->getVFX().playerDmgTextB);         // player damage text color
                            EmitAudioEvent(SoundID::kPlayerHit, 1.f, px, py, 32); // player hit sound
                            gPlayerHitFlash.trigger();                            // screen-edge hit flash
                            gScreenShake.trigger(dr->getVFX().contactShakeMag, dr->getVFX().contactShakeDur);
                        }
                    }
                }

                // player death detection must run EVERY frame, not only on
                // the contact-damage tick; deaths from non-contact sources
                // (sprays, AOE, death-explosion, poison, etc.) otherwise never
                // trigger the ResultSnapshot/ResultScreenState. Also gate on the
                // result screen not already being active so we snapshot once.
                // Revive card: intercept the first fatal hit each run.
                if (php.current <= 0.f && IsReviveReady()) {
                    php.current = dr->getPlayer().reviveHpRestore;
                    pDash.iframeTimer = dr->getPlayer().reviveIframeDuration;
                    pDash.iframeActive = true;
                    gUpgradeBonuses.reviveConsumed = true;

                    // Revive feedback is deliberately non-verbal: an explosion,
                    // camera pulse, and the existing level-up sound. The HUD icon changes state
                    // separately without showing a READY/USED label.
                    const auto& vfx = dr->getVFX();
                    pe.world()
                        .entity()
                        .add<ActiveTag>()
                        .add<ExplosionFxTag>()
                        .set<TransformComponent>({px, py})
                        .set<ExplosionFx>({0.f, std::max(48.f, phbR * 5.f), 0.f, 0.45f, 80, 230, 220, true});
                    gScreenShake.trigger(vfx.bossDeathShakeMag, vfx.contactShakeDur);
                    EmitAudioEvent(SoundID::kLevelUp, 1.f, px, py, 0);
                }

                const ResultScreenState* rss = pe.try_get<ResultScreenState>();
                if (php.current <= 0.f && (!rss || !rss->triggered)) {
                    php.current = 0.f;
                    gHitStop.trigger(dr->getVFX().hitStopDuration);
                    {
                        const auto& vfx = dr->getVFX();
                        pe.world()
                            .entity()
                            .add<ActiveTag>()
                            .add<ExplosionFxTag>()
                            .set<TransformComponent>({px, py})
                            .set<ExplosionFx>({0.f, vfx.playerDeathShockwaveRadius, 0.f,
                                               vfx.playerDeathShockwaveLifetime, vfx.playerDeathR, vfx.playerDeathG,
                                               vfx.playerDeathB, true});
                        pe.world()
                            .entity()
                            .add<ActiveTag>()
                            .add<ExplosionFxTag>()
                            .set<TransformComponent>({px, py})
                            .set<ExplosionFx>({0.f, vfx.playerDeathShockwaveRadius * 1.5f, 0.f,
                                               vfx.playerDeathShockwaveLifetime * 1.6f, 70, 215, 255, true});
                        gScreenShake.trigger(vfx.playerDeathShakeMag, vfx.playerDeathShakeDur);
                        EmitAudioEvent(SoundID::kPlayerDeath, 1.f, px, py, 0);
                    }
                    // The entity remains active so its last velocity can decay
                    // during the death transition, but the destroyed hull must
                    // disappear immediately instead of drifting intact.
                    if (const RenderComponent* current = pe.try_get<RenderComponent>()) {
                        RenderComponent hidden = *current;
                        hidden.a = 0;
                        pe.set<RenderComponent>(hidden);
                    }
#ifdef _DEBUG
                    std::cout << "[Combat] PLAYER DEAD - survived " << stats.survivalTime
                              << "s, kills: " << stats.killCount << '\n';
#endif

                    // Snapshot now; the app-level death transition activates
                    // the result screen only after drift and fade-to-black.
                    ResultSnapshot snap{};
                    snap.kills = stats.killCount;
                    snap.bossKills = stats.bossKills;
                    snap.gems = stats.gemsCollected;
                    snap.energyCrystals = stats.energyCrystals;
                    snap.survivalTime = stats.survivalTime;
                    snap.threatLevel = gSpawnDirector.threatLevel();
                    snap.upgrades = stats.upgradeCount;
                    snap.dashes = stats.dashCount;
                    snap.bulletDamage = stats.bulletDamage;
                    snap.totalDamage = stats.totalDamage;
                    // EC reward.
                    {
                        int base = calcEarnedEC(stats.survivalTime, stats.bossKills, dr);
                        // EC bonus branch multiplier.
                        snap.earnedEC = static_cast<int>(std::round(base * gTechTreeBonuses.ecBonusMult));
                    }
                    snap.rewardApplied = false;
                    pe.set<ResultSnapshot>(snap);

                    pe.set<ResultScreenState>({false, false, false, true});
                }
            });

            // Death detection: HP <= 0 -> DeadTag.
            qHPAll.each([](flecs::entity e, HPComponent& hp) {
                if (hp.current <= 0.f && !e.has<DeadTag>())
                    e.add<DeadTag>();
            });

            constexpr int kMaxActiveEnemyDeathCues = 16;
            int activeEnemyDeathCues = CountDeathCues();

            // Process dead enemies: gem drop + pool release.
            qDead.each([&](flecs::entity e, const TransformComponent& pos, const HitboxComponent& hb) {
                HandleSpecialEnemyDeath(e);
                const HazardKillOutcome* outcome = e.try_get<HazardKillOutcome>();
                const bool grantsRewards = !outcome || outcome->grantsDeathRewards;
                const bool grantsStats = !outcome || outcome->grantsPlayerStats;
                const bool triggersOnKill = !outcome || outcome->triggersOnKillWeapons;
                const GemDropWeights* gw = e.try_get<GemDropWeights>();
                if (e.has<CollectorState>()) {
                    DropCollectorGems(e, pos.x, pos.y);
                } else if (grantsRewards && gw) {
                    const int tier =
                        tierFromWeights(*gw, gSpawnDirector.threatLevel(), dr->getGemDrop().tierShiftPerLevel);
                    const int gemCount = outcome ? std::max(1, outcome->gemDropMultiplier) : 1;
                    for (int g = 0; g < gemCount; ++g)
                        spawnGem(pos.x, pos.y, tier, pm, dr);
                } else if (grantsRewards) {
                    std::cerr << "[Combat] ERROR: active enemy died without "
                                 "GemDropWeights; no fallback gem emitted\n";
                }
                const SpriteComponent* deathSprite = e.try_get<SpriteComponent>();
                SoundId deathCue = SoundID::kEnemyDeath;
                if (e.has<CollectorState>())
                    deathCue = SoundID::kCollectorDeath;
                else if (deathSprite) {
                    if (deathSprite->type == static_cast<int>(SpriteType::Beta))
                        deathCue = SoundID::kBetaDeath;
                    if (deathSprite->type == static_cast<int>(SpriteType::Gamma))
                        deathCue = SoundID::kGammaDeath;
                    if (deathSprite->type == static_cast<int>(SpriteType::Hollow))
                        deathCue = SoundID::kHollowDeath;
                }
                EmitAudioEvent(deathCue, 0.9f, pos.x, pos.y, 150); // enemy death sound
                const RenderComponent* deathRender = e.try_get<RenderComponent>();
                const auto deathType = deathSprite ? static_cast<SpriteType>(deathSprite->type) : SpriteType::Player;
                if (activeEnemyDeathCues < kMaxActiveEnemyDeathCues && deathSprite && deathRender &&
                    SpawnShatterCue(pos.x, pos.y, shatterToneFor(deathType))) {
                    ++activeEnemyDeathCues;
                }
                const auto* mutState = e.try_get<EnemyMutationState>();
                const bool heavyOrElite =
                    (mutState && mutState->appliedMutations > 0) ||
                    (deathType != SpriteType::Mimic && deathType != SpriteType::Beta);
                gScreenShake.trigger(dr->getVFX().enemyDeathShakeMag, dr->getVFX().enemyDeathShakeDur);
                if (heavyOrElite && sHeavyKillHitstopCooldown <= 0.f) {
                    gHitStop.trigger(dr->getVFX().heavyKillHitStop);
                    sHeavyKillHitstopCooldown = dr->getVFX().heavyKillHitStopCooldown;
                }

                // Update player kill count
                if (grantsStats) {
                    qPlayer.each([](flecs::entity, const TransformComponent&, const HitboxComponent&, HPComponent&,
                                    DashState&, GameStats& stats) { stats.killCount++; });
                }

                // Seed Gun on-kill: fire bullets from enemy death position.
                if (triggersOnKill) {
                    qPlayerWeapons.each([&](const PlayerWeapons& pw) {
                        for (int s = 0; s < pw.count; ++s) {
                            const WeaponInstance& inst = pw.slots[s];
                            if (inst.defId < 0)
                                continue;
                            const WeaponDef& def = dr->getWeapon(inst.defId);
                            if (def.onKillShotChance > 0.f && randF(s_combatRng) < def.onKillShotChance) {
                                const int familyId = WeaponFamilyBaseDefId(def, dr->getAllWeapons());
                                fireWeaponOnKill(pos.x, pos.y, def, WeaponFamilyDamageMultiplier(pw, familyId));
                            }
                        }
                    });
                }

                // The pool hands this entity, id included, to the next enemy. A bullet that
                // pierced the dead one must not treat the newcomer as already hit.
                qPiercingBullets.each([id = e.id()](PierceData& pierce) {
                    for (int i = 0; i < pierce.hitCount; ++i) {
                        if (pierce.hitSet[i] == id) {
                            pierce.hitSet[i] = pierce.hitSet[--pierce.hitCount];
                            break;
                        }
                    }
                });

                e.remove<DeadTag>();
                pm->release(e, PoolType::Enemy);
            });

            // Boss teardown, optional drops/stats, and Seed on-kill behavior.
            qDeadBoss.each([&world, &qPlayer, &qPlayerWeapons, dr](flecs::entity e, const TransformComponent& pos) {
                const HazardKillOutcome* outcome = e.try_get<HazardKillOutcome>();
                const bool grantsRewards = !outcome || outcome->grantsDeathRewards;
                const bool grantsStats = !outcome || outcome->grantsPlayerStats;
                const bool triggersOnKill = !outcome || outcome->triggersOnKillWeapons;
                if (grantsRewards)
                    SpawnWeaponSet(world, pos.x, pos.y);
                if (const auto* render = e.try_get<RenderComponent>())
                    SpawnBossBlastCue(pos.x, pos.y, render->size);
                EmitAudioEvent(SoundID::kBossDeath, 1.f, pos.x, pos.y, 0); // boss death cue (highest priority)
                gHitStop.trigger(dr->getVFX().bossDeathHitStop);
                gScreenShake.trigger(dr->getVFX().bossDeathShakeMag, dr->getVFX().bossDeathShakeDur);

                qPlayer.each([grantsStats](flecs::entity, const TransformComponent&, const HitboxComponent&,
                                           HPComponent&, DashState& dash, GameStats& stats) {
                    if (grantsStats) {
                        stats.killCount++;
                        stats.bossKills++; // track boss deaths separately
                    }
                    dash.disabled = false; // Auto-clear boss aura effect
                });

                if (triggersOnKill) {
                    qPlayerWeapons.each([&](const PlayerWeapons& pw) {
                        for (int s = 0; s < pw.count; ++s) {
                            const WeaponInstance& inst = pw.slots[s];
                            if (inst.defId < 0)
                                continue;
                            const WeaponDef& def = dr->getWeapon(inst.defId);
                            if (def.onKillShotChance <= 0.f || randF(s_combatRng) >= def.onKillShotChance)
                                continue;
                            const int familyId = WeaponFamilyBaseDefId(def, dr->getAllWeapons());
                            fireWeaponOnKill(pos.x, pos.y, def, WeaponFamilyDamageMultiplier(pw, familyId));
                        }
                    });
                }

                e.destruct(); // Boss not pooled; destroy entity entirely
            });
        });
}
