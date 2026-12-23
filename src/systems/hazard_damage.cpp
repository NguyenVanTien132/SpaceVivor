#include "hazard_internal.hpp"

#include "components/boss_abilities.hpp"
#include "components/bullet_effects.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spawn_director.hpp"
#include "render/camera_state.hpp"
#include "systems/audio_system.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/devtool_state.hpp"
#include "systems/special_enemy_system.hpp"
#include "components/special_enemies.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_system.hpp"

#include <raylib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace hazard_detail;

namespace {

bool isPlayerProtectedFromDamage(flecs::entity target) {
    if (!target.has<PlayerTag>())
        return false;
    if (gDevToolPlayerInvincible)
        return true;
    const DashState* dash = target.try_get<DashState>();
    return dash && dash->iframeActive;
}
bool targetWithinRadius(const TransformComponent& center, const TransformComponent& target, flecs::entity targetEntity,
                        const HitboxComponent* hitbox, float radius) {
    const float dx = target.x - center.x;
    const float dy = target.y - center.y;
    float targetRadius = hitbox ? std::max(0.f, hitbox->radius) : 0.f;
    if (hitbox && targetEntity.has<PlayerTag>())
        targetRadius = EffectivePlayerHitboxRadius(targetRadius);
    const float expanded = radius + targetRadius;
    return lengthSquared(dx, dy) <= expanded * expanded;
}

} // namespace

namespace hazard_detail {

void damageTarget(flecs::world& world, flecs::entity target, float rawDamage, const HazardKillOutcome& outcome) {
    if (!target.is_alive() || !target.has<ActiveTag>() || rawDamage <= 0.f || isPlayerProtectedFromDamage(target))
        return;
    HPComponent* hp = target.try_get_mut<HPComponent>();
    if (!hp || hp->current <= 0.f)
        return;
    float damage = rawDamage * EnemyDamageTakenMultiplier(target);
    if (BossDamageCapState* cap = target.try_get_mut<BossDamageCapState>()) {
        const float maxAllowed = hp->max * cap->maxDmgFractionPerSecond;
        const float remaining = std::max(0.f, maxAllowed - cap->damageInWindow);
        damage = std::min(damage, remaining);
        cap->damageInWindow += damage;
    }
    if (damage <= 0.f)
        return;
    const bool lethalEnemyHit = target.has<EnemyTag>() && damage >= hp->current;
    hp->current -= damage;
    if (FlashComponent* flash = target.try_get_mut<FlashComponent>())
        *flash = {.16f, .16f, 255, 175, 100};
    else
        target.set<FlashComponent>({.16f, .16f, 255, 175, 100});
    if (target.has<PlayerTag>()) {
        gPlayerHitFlash.trigger();
        gScreenShake.trigger(std::min(5.f, 1.5f + damage * .04f), .16f);
        const auto& pos = target.get<TransformComponent>();
        EmitAudioEvent(SoundID::kPlayerHit, 1.f, pos.x, pos.y, 32);
    }
    const auto& vfx = gDataRegistry.getVFX();
    const bool playerHit = target.has<PlayerTag>();
    SpawnDamageText(target.get<TransformComponent>().x, target.get<TransformComponent>().y, damage,
                    playerHit ? vfx.playerDmgTextR : 255, playerHit ? vfx.playerDmgTextG : 171,
                    playerHit ? vfx.playerDmgTextB : 112, false);
    if (outcome.grantsPlayerStats && target.has<EnemyTag>()) {
        // Match the bullet-stat convention: count final post-reduction damage,
        // including overkill, while keeping ability damage out of bulletDamage.
        world.query_builder<GameStats>().with<PlayerTag>().with<ActiveTag>().build().each(
            [damage](GameStats& stats) { stats.totalDamage += damage; });
    }
    // Adding a component can move an entity to a different Flecs table. Apply
    // damage before that structural change so the HP pointer is never reused
    // after its table has moved during direct helper calls.
    if (lethalEnemyHit)
        target.set<HazardKillOutcome>(outcome);
}

} // namespace hazard_detail

namespace {

void addOrRefreshSlow(flecs::entity target, float duration, float multiplier) {
    if (!target.is_alive() || duration <= 0.f)
        return;
    const float clampedMultiplier = std::clamp(multiplier, 0.1f, 1.f);
    if (HazardSlowEffect* current = target.try_get_mut<HazardSlowEffect>()) {
        current->remainingSeconds = std::max(current->remainingSeconds, duration);
        current->multiplier = std::min(current->multiplier, clampedMultiplier);
    } else {
        target.set<HazardSlowEffect>({duration, clampedMultiplier});
    }
}
void ensurePickupMotion(flecs::entity pickup, float duration, float multiplier) {
    if (!pickup.is_alive())
        return;
    // Static pickups stay static under a slow-only blast. A later black-hole
    // pull can add temporary velocity through the dedicated pickup query.
    addOrRefreshSlow(pickup, duration, multiplier);
}
void applySlowToWorld(flecs::world& world, float x, float y, float radius, float seconds, float multiplier,
                      bool enemiesOnly) {
    flecs::query<const TransformComponent> qMobile =
        world.query_builder<const TransformComponent>().with<ActiveTag>().with<VelocityComponent>().build();
    qMobile.each([&](flecs::entity entity, const TransformComponent& pos) {
        if (entity.has<DamageTextTag>() || entity.has<ExplosionFxTag>() || (enemiesOnly && !entity.has<EnemyTag>()))
            return;
        const TransformComponent center{x, y};
        if (targetWithinRadius(center, pos, entity, entity.try_get<HitboxComponent>(), radius))
            addOrRefreshSlow(entity, seconds, multiplier);
    });

    auto slowStationaryPickups = [&](auto query) {
        if (enemiesOnly)
            return;
        query.each([&](flecs::entity entity, const TransformComponent& pos, const HitboxComponent& hitbox) {
            const TransformComponent center{x, y};
            if (targetWithinRadius(center, pos, entity, &hitbox, radius))
                ensurePickupMotion(entity, seconds, multiplier);
        });
    };
    slowStationaryPickups(world.query_builder<const TransformComponent, const HitboxComponent>()
                              .with<HealthPickupTag>()
                              .with<ActiveTag>()
                              .without<VelocityComponent>()
                              .build());
    slowStationaryPickups(world.query_builder<const TransformComponent, const HitboxComponent>()
                              .with<MagnetBoostTag>()
                              .with<ActiveTag>()
                              .without<VelocityComponent>()
                              .build());
    slowStationaryPickups(world.query_builder<const TransformComponent, const HitboxComponent>()
                              .with<WeaponEntityTag>()
                              .with<ActiveTag>()
                              .without<VelocityComponent>()
                              .build());
}
void applyExplosionDamage(flecs::world& world, float x, float y, float radius, float damage,
                          const HazardKillOutcome& policy, bool enemiesOnly, bool includePlayer) {
    world.query_builder<const TransformComponent, const HitboxComponent, HPComponent>().with<ActiveTag>().build().each(
        [&](flecs::entity target, const TransformComponent& position, const HitboxComponent& hitbox, HPComponent& hp) {
            if (hp.current <= 0.f)
                return;
            if (enemiesOnly && !target.has<EnemyTag>())
                return;
            if (!includePlayer && target.has<PlayerTag>())
                return;
            const TransformComponent center{x, y};
            if (!targetWithinRadius(center, position, target, &hitbox, radius))
                return;
            damageTarget(world, target, damage, policy);
        });
}

} // namespace

namespace hazard_detail {

void processMineExplosion(flecs::world& world, flecs::entity mineEntity, MineHazard& mine,
                          const TransformComponent& position) {
    if (!mine.effectPending)
        return;
    mine.effectPending = false;
    EmitAudioEvent(SoundID::kExplosion, 1.f, position.x, position.y, 70);
    mine.detonated = true;
    mine.effectRemaining = kMineBlastSeconds;

    applyExplosionDamage(world, position.x, position.y, mine.blastRadius, mine.damage,
                         HazardKillOutcome{false, true, true}, false, true);
    (void)mineEntity;
}
void processBlackHoleExplosion(flecs::world& world, BlackHoleHazard& hole, const TransformComponent& position) {
    if (!hole.effectPending)
        return;
    hole.effectPending = false;
    EmitAudioEvent(SoundID::kBlackholeBurst, 1.f, position.x, position.y, 15);
    if (hole.owner == HazardOwner::Player) {
        // Everything the hole dragged in feeds its blast. The kills are the
        // player's: they pay out XP, gems and on-kill weapons like a bullet kill.
        const TransformComponent center{position.x, position.y};
        int objects = 0;
        world.query_builder<const TransformComponent, const HitboxComponent, const HPComponent>()
            .with<EnemyTag>()
            .with<ActiveTag>()
            .build()
            .each([&](flecs::entity target, const TransformComponent& pos, const HitboxComponent& hb,
                      const HPComponent& hp) {
                if (hp.current > 0.f && targetWithinRadius(center, pos, target, &hb, hole.maximumPullRadius))
                    ++objects;
            });
        // Player black holes pay double gems: every gem they drew in is duplicated here,
        // and kills from the blast below drop two (gemDropMultiplier).
        struct GemCopy {
            TransformComponent pos;
            GemData data;
            HitboxComponent hitbox;
            RenderComponent render;
            SpriteComponent sprite;
        };
        std::vector<GemCopy> gemCopies;
        world.query_builder<const TransformComponent, const GemData, const HitboxComponent, const RenderComponent,
                            const SpriteComponent>()
            .with<GemTag>()
            .with<ActiveTag>()
            .build()
            .each([&](const TransformComponent& pos, const GemData& data, const HitboxComponent& hb,
                      const RenderComponent& render, const SpriteComponent& sprite) {
                if (lengthSquared(pos.x - position.x, pos.y - position.y) <=
                    hole.maximumPullRadius * hole.maximumPullRadius) {
                    ++objects;
                    gemCopies.push_back({pos, data, hb, render, sprite});
                }
            });
        for (const GemCopy& copy : gemCopies) {
            auto gem = gPoolManager.acquire(PoolType::Gem);
            if (!gem.is_valid())
                break;
            gem.add<ActiveTag>()
                .set<TransformComponent>(copy.pos)
                .set<VelocityComponent>({})
                .set<HitboxComponent>(copy.hitbox)
                .set<GemData>(copy.data)
                .set<RenderComponent>(copy.render)
                .set<SpriteComponent>(copy.sprite);
        }
        // Enemy bullets inside the hole are swallowed, and count too.
        std::vector<flecs::entity> swallowed;
        world.query_builder<const TransformComponent>().with<EnemyBulletTag>().with<ActiveTag>().build().each(
            [&](flecs::entity bullet, const TransformComponent& pos) {
                if (lengthSquared(pos.x - position.x, pos.y - position.y) <=
                    hole.maximumPullRadius * hole.maximumPullRadius)
                    swallowed.push_back(bullet);
            });
        objects += static_cast<int>(swallowed.size());
        for (flecs::entity bullet : swallowed)
            releaseHazardEntity(world, bullet, PoolType::Bullet);

        const float bonus = std::min(hole.maxBonus, hole.perObjectBonus * static_cast<float>(objects));
        applyExplosionDamage(world, position.x, position.y, hole.blastRadius, hole.blastDamage * (1.f + bonus),
                             HazardKillOutcome{true, true, true, 2},
                             /*enemiesOnly=*/true, /*includePlayer=*/false);
        return;
    }
    const HazardKillOutcome noCreditNoRewards{false, false, false};
    applyExplosionDamage(world, position.x, position.y, hole.blastRadius, hole.blastDamage, noCreditNoRewards,
                         /*enemiesOnly=*/false, /*includePlayer=*/true);
}

} // namespace hazard_detail

void ApplyEnemyHazardDamage(flecs::world& world, flecs::entity target, float damage) {
    damageTarget(world, target, damage, {false, true, true});
}
void ApplyPlayerFrostSlow(flecs::entity target, float seconds, float multiplier) {
    addOrRefreshSlow(target, seconds, multiplier);
}
bool IsDebuffImmune(flecs::entity target) {
    const DashState* dash = target.try_get<DashState>();
    return dash && (dash->iframeActive || dash->debuffGraceTimer > 0.f);
}
void ClearDebuffs(flecs::entity target) {
    target.remove<HazardSlowEffect>();
    target.remove<CooldownSlowEffect>();
    if (PoisonExposure* poison = target.try_get_mut<PoisonExposure>())
        *poison = {};
}
void ApplyHazardSlow(flecs::entity target, float seconds, float multiplier) {
    if (!IsDebuffImmune(target))
        addOrRefreshSlow(target, seconds, multiplier);
}
void ApplyCooldownSlow(flecs::entity target, float seconds, float slowFraction) {
    if (!target.is_alive() || seconds <= 0.f || slowFraction <= 0.f || IsDebuffImmune(target))
        return;
    if (CooldownSlowEffect* current = target.try_get_mut<CooldownSlowEffect>()) {
        current->remainingSeconds = std::max(current->remainingSeconds, seconds);
        current->slowFraction = std::max(current->slowFraction, slowFraction);
    } else {
        target.set<CooldownSlowEffect>({seconds, slowFraction});
    }
}
void TickCooldownSlow(flecs::entity target, float dt) {
    CooldownSlowEffect* effect = target.try_get_mut<CooldownSlowEffect>();
    if (!effect)
        return;
    effect->remainingSeconds -= dt;
    if (effect->remainingSeconds <= 0.f)
        target.remove<CooldownSlowEffect>();
}
float CooldownTickScale(flecs::entity target) {
    const CooldownSlowEffect* effect = target.try_get<CooldownSlowEffect>();
    if (!effect || effect->remainingSeconds <= 0.f)
        return 1.f;
    return 1.f - std::clamp(effect->slowFraction, 0.f, 0.9f);
}
