#include "systems/enemy_ai_system.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "core/ecs_world.hpp"
#include "core/spawn_director_model.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/gameplay.hpp"
#include "components/hazards.hpp"
#include "components/special_enemies.hpp"
#include "components/collector.hpp"
#include "components/tags.hpp"
#include "components/bullet_effects.hpp"
#include "components/boss_abilities.hpp"
#include "components/rendering.hpp"
#include "systems/boss_ability_system.hpp"
#include "systems/enemy_mutation.hpp"
#include "systems/ability_effects.hpp"
#include "systems/audio_system.hpp"
#include "data/data_registry.hpp"

#include <algorithm>
#include <cmath>

void ClearRangedTelegraph(flecs::entity e, AIState& ai) {
    ai.telegraphTimer = 0.f;
    // Restore the tint from enemies.json (the telegraph flashes the hull white).
    auto* rc = e.try_get_mut<RenderComponent>();
    if (!rc)
        return;
    const auto* mutations = e.try_get<EnemyMutationState>();
    if (!mutations || !EnemyMutationTint(*mutations, rc->r, rc->g, rc->b)) {
        const EnemyData& gd = gDataRegistry.getEnemy("gamma");
        rc->r = gd.colorR;
        rc->g = gd.colorG;
        rc->b = gd.colorB;
    }
}

void RegisterEnemyAISystem(flecs::world& world) {
    flecs::query<const TransformComponent, const VelocityComponent> qPlayer =
        world.query_builder<const TransformComponent, const VelocityComponent>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, const VelocityComponent, const DecoyData> qDecoy =
        world.query_builder<const TransformComponent, const VelocityComponent, const DecoyData>()
            .with<DecoyEntityTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, VelocityComponent, AIState> qEnemy =
        world.query_builder<const TransformComponent, VelocityComponent, AIState>()
            .with<EnemyTag>()
            .with<ActiveTag>()
            .build();

    world.system("EnemyAISystem").kind(PhaseMovement).run([qPlayer, qDecoy, qEnemy](flecs::iter& it) {
        float dt = it.delta_time();
        if (IsTimeFrozen(it.world()))
            return;

        float px = 0.f;
        float py = 0.f;
        float pvx = 0.f;
        float pvy = 0.f;
        qPlayer.each([&](flecs::entity player, const TransformComponent& pp, const VelocityComponent& pv) {
            px = pp.x;
            py = pp.y;
            const HazardMotionState* motion = player.try_get<HazardMotionState>();
            pvx = motion && motion->hasActualVelocity ? motion->actualVx : pv.vx;
            pvy = motion && motion->hasActualVelocity ? motion->actualVy : pv.vy;
        });

        static thread_local std::vector<EnemyAIDecoyTarget> decoys;
        decoys.clear();
        qDecoy.each([&](flecs::entity decoyEntity, const TransformComponent& position,
                        const VelocityComponent& velocity, const DecoyData& decoy) {
            const HazardMotionState* motion = decoyEntity.try_get<HazardMotionState>();
            const float actualVx = motion && motion->hasActualVelocity ? motion->actualVx : velocity.vx;
            const float actualVy = motion && motion->hasActualVelocity ? motion->actualVy : velocity.vy;
            decoys.push_back({position.x, position.y, actualVx, actualVy, decoy.radius});
        });

        qEnemy.each([&](flecs::entity e, const TransformComponent& pos, VelocityComponent& vel, AIState& ai) {
            if (dt <= 0.f)
                return;
            const bool suppressed = IsSuppressedFor(e);
            // Suppressed Collectors and Carriers are chased like any other enemy.
            if (e.has<CollectorState>() && !suppressed)
                return;
            if (const auto* special = e.try_get<SpecialEnemyState>();
                special && special->tuning.kind == EnemyMechanic::Carrier && !suppressed)
                return;
            if (const auto* special = e.try_get<SpecialEnemyState>(); special && special->armed) {
                vel = {};
                return;
            }
            // A lunging bomber keeps the heading and speed its own step sets.
            if (const auto* special = e.try_get<SpecialEnemyState>(); special && special->lunging)
                return;
            // If it is a Boss performing telegraph or charge attack, bypass normal AI steering
            if (e.has<BossAbilitySet>()) {
                const BossAbilitySet* bas = e.try_get<BossAbilitySet>();
                if (bas->isCharging) {
                    const auto& bcfg = gDataRegistry.getBossAbilities();
                    const float threatT = ComputeLinearThreatT(bas->threatLevel, 1, bcfg.scalingThreatLevelEnd);
                    const float speed = bcfg.chargeSpeed * (1.0f + bcfg.scalingChargeSpeedBonus * threatT);
                    vel.vx = bas->chargeDirX * speed;
                    vel.vy = bas->chargeDirY * speed;
                    return;
                }
                if (bas->chargeTimer > 0.f) {
                    vel.vx = 0.f;
                    vel.vy = 0.f;
                    return;
                }
            }

            const EnemyAISimTarget target = EnemyAISelectTarget(pos.x, pos.y, px, py, pvx, pvy, decoys);

            switch (suppressed ? AIMovementType::DirectSeek : ai.movementType) {
            case AIMovementType::DirectSeek:
                EnemyAIDirectSeekStep(vel, ai, target, dt);
                break;
            case AIMovementType::Pursuit:
                EnemyAIPursuitStep(vel, ai, target, dt);
                break;
            case AIMovementType::OffsetFlanking:
                EnemyAIOffsetFlankingStep(vel, ai, target, dt);
                break;
            case AIMovementType::StateMachine: {
                const int previousPhase = ai.phase;
                EnemyAIStateMachineStep(vel, ai, target, dt);
                if (ai.phase == 1 && previousPhase != 1)
                    EmitAudioEvent(SoundID::kHollowDash, .75f, pos.x, pos.y, 65);
            } break;
            }

            // Ranged attack (Gamma): movement, range checks, and firing all use
            // the same selected target (nearest eligible decoy, otherwise player).
            if (!suppressed && ai.fireCooldown > 0.f && !e.has<BossTag>()) {
                const auto* mutation = e.try_get<EnemyMutationState>();
                const uint8_t shooterColor = mutation && mutation->grantedRanged ? 2 : 0;
                if (ai.openingShotPending) {
                    ai.openingShotPending = false;
                    float dirX = 0.f, dirY = 0.f;
                    if (EnemyAIDirectionToTarget(target, dirX, dirY)) {
                        SpawnEnemyBullet(pos.x, pos.y, dirX, dirY, ai.fireBulletSpeed, ai.fireBulletRadius,
                                         ai.fireBulletLifetime, ai.fireBulletDamage, shooterColor);
                        EmitAudioEvent(SoundID::kEnemyFire, 0.8f, pos.x, pos.y, 100);
                    }
                }
                constexpr float kGammaAimLockWindow = 0.22f;
                if (ai.telegraphTimer <= 0.f || ai.telegraphTimer > kGammaAimLockWindow) {
                    EnemyAIDirectionToTarget(target, ai.rangedAimX, ai.rangedAimY);
                }
                if (ai.telegraphTimer > 0.f) {
                    ai.telegraphTimer -= dt;
                    if (ai.telegraphTimer <= 0.f) {
                        float dirX = ai.rangedAimX, dirY = ai.rangedAimY;
                        if (std::hypot(dirX, dirY) > 1e-4f || EnemyAIDirectionToTarget(target, dirX, dirY)) {
                            SpawnEnemyBullet(pos.x, pos.y, dirX, dirY, ai.fireBulletSpeed, ai.fireBulletRadius,
                                             ai.fireBulletLifetime, ai.fireBulletDamage, shooterColor);
                            EmitAudioEvent(SoundID::kEnemyFire, 0.8f, pos.x, pos.y, 100);
                        }
                        ai.fireTimer = ai.fireCooldown;
                        ClearRangedTelegraph(e, ai);
                    }
                } else {
                    ai.fireTimer -= dt;
                    if (ai.fireTimer <= 0.f) {
                        float ddx = target.px - pos.x;
                        float ddy = target.py - pos.y;
                        if (ddx * ddx + ddy * ddy <= ai.attackRange * ai.attackRange) {
                            if (ai.fireTelegraphTime <= 0.f) {
                                float dirX = 0.f, dirY = 0.f;
                                if (EnemyAIDirectionToTarget(target, dirX, dirY)) {
                                    SpawnEnemyBullet(pos.x, pos.y, dirX, dirY, ai.fireBulletSpeed, ai.fireBulletRadius,
                                                     ai.fireBulletLifetime, ai.fireBulletDamage, shooterColor);
                                    EmitAudioEvent(SoundID::kEnemyFire, .8f, pos.x, pos.y, 100);
                                    ai.fireTimer = ai.fireCooldown;
                                }
                                return;
                            }
                            EmitAudioEvent(SoundID::kEnemyWarning, .65f, pos.x, pos.y, 25);
                            ai.telegraphTimer = ai.fireTelegraphTime; // start telegraph
                            if (auto* rc = e.try_get_mut<RenderComponent>()) { // white flash
                                rc->r = 255;
                                rc->g = 255;
                                rc->b = 255;
                            }
                        }
                        // out of range: retry next frame (timer stays <= 0)
                    }
                }
            }
        });
    });
}
