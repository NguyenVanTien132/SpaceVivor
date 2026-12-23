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
#include "components/special_enemies.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_system.hpp"

#include "systems/ability_effects.hpp"
#include <raylib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace hazard_detail;

namespace {

struct BlackHoleField {
    float x = 0.f;
    float y = 0.f;
    float radius = 0.f;
    float maxAcceleration = 0.f;
    bool playerOwned = false;
    float bossPullFactor = 1.f;
};
// A player black hole pulls only what the player wants dragged in.
bool pulledByPlayerHole(flecs::entity entity) {
    return entity.has<EnemyTag>() || entity.has<EnemyBulletTag>() || entity.has<GemTag>();
}
float blackHolePullRadius(const BlackHoleHazard& hole) {
    const float growth = hole.growthSeconds > 0.f ? clamp01(hole.ageSeconds / hole.growthSeconds) : 1.f;
    return hole.initialPullRadius + (hole.maximumPullRadius - hole.initialPullRadius) * growth;
}
struct PickupPullQueries {
    flecs::query<const TransformComponent, const HitboxComponent> health;
    flecs::query<const TransformComponent, const HitboxComponent> magnet;
    flecs::query<const TransformComponent, const HitboxComponent> weapon;
};

struct PlayerSensorInfo {
    float x = 0.f;
    float y = 0.f;
    float radius = 0.f;
    bool alive = false;
};

void applyPullToNewPickups(const PickupPullQueries& queries, const std::vector<BlackHoleField>& fields, float dt) {
    if (fields.empty())
        return;
    auto pullPickup = [&](flecs::entity entity, const TransformComponent& pos, const HitboxComponent& hitbox) {
        float ax = 0.f;
        float ay = 0.f;
        for (const BlackHoleField& field : fields) {
            if (field.playerOwned)
                continue; // player holes never drag pickups
            const float dx = field.x - pos.x;
            const float dy = field.y - pos.y;
            const float distSq = lengthSquared(dx, dy);
            if (distSq <= 1.f || distSq >= field.radius * field.radius)
                continue;
            const float dist = std::sqrt(distSq);
            const float remaining = 1.f - dist / field.radius;
            const float acceleration = field.maxAcceleration * std::pow(remaining, .75f);
            ax += dx / dist * acceleration;
            ay += dy / dist * acceleration;
        }
        const float accelerationSq = lengthSquared(ax, ay);
        if (accelerationSq > kMaxCombinedAcceleration * kMaxCombinedAcceleration) {
            const float scale = kMaxCombinedAcceleration / std::sqrt(accelerationSq);
            ax *= scale;
            ay *= scale;
        }
        if (lengthSquared(ax, ay) <= 0.f)
            return;
        (void)hitbox;
        VelocityComponent& velocity = entity.ensure<VelocityComponent>();
        entity.ensure<HazardMotionState>();
        entity.add<HazardPickupDrift>();
        const HazardSlowEffect* slow = entity.try_get<HazardSlowEffect>();
        const float multiplier = slow && slow->remainingSeconds > 0.f ? std::clamp(slow->multiplier, 0.1f, 1.f) : 1.f;
        velocity.vx = velocity.vx * multiplier + ax * dt;
        velocity.vy = velocity.vy * multiplier + ay * dt;
    };

    auto pullQuery = [&](const flecs::query<const TransformComponent, const HitboxComponent>& query) {
        query.each([&](flecs::entity entity, const TransformComponent& pos, const HitboxComponent& hitbox) {
            pullPickup(entity, pos, hitbox);
        });
    };
    pullQuery(queries.health);
    pullQuery(queries.magnet);
    pullQuery(queries.weapon);
}
void restorePreviousSlow(flecs::entity entity, VelocityComponent& velocity, HazardMotionState& state) {
    state.actualVx = velocity.vx;
    state.actualVy = velocity.vy;
    state.hasActualVelocity = true;
    if (!state.hasAppliedSlow)
        return;

    const float multiplier = std::clamp(state.appliedSlowMultiplier, 0.1f, 1.f);
    const float outputDx = velocity.vx - state.slowOutputVx;
    const float outputDy = velocity.vy - state.slowOutputVy;
    const float outputDeviationSq = lengthSquared(outputDx, outputDy);
    const float outputSpeed = std::sqrt(lengthSquared(state.slowOutputVx, state.slowOutputVy));
    const float hardOverrideThreshold = std::max(150.f, outputSpeed * 2.f + 100.f);
    if (outputDeviationSq <= hardOverrideThreshold * hardOverrideThreshold) {
        // Invert last frame's slow transform. Keep the force delta so the
        // field actually changes controller state instead of being erased on
        // the next restore. Small collision/separation deltas remain additive.
        velocity.vx = (velocity.vx - state.appliedForceVx) / multiplier + state.appliedForceVx;
        velocity.vy = (velocity.vy - state.appliedForceVy) / multiplier + state.appliedForceVy;
    }
    state.hasAppliedSlow = false;
    state.appliedSlowMultiplier = 1.f;
    state.appliedForceVx = 0.f;
    state.appliedForceVy = 0.f;
}
void applyMineSensorQueries(const std::vector<PlayerSensorInfo>& players, flecs::entity mineEntity, MineHazard& mine,
                            const TransformComponent& minePos) {
    bool detected = false;
    // Boss and enemy mines arm against the player.
    for (const PlayerSensorInfo& player : players) {
        if (!player.alive)
            continue;
        const float dx = player.x - minePos.x;
        const float dy = player.y - minePos.y;
        const float expanded = mine.sensorRadius + player.radius;
        if (lengthSquared(dx, dy) <= expanded * expanded) {
            detected = true;
            break;
        }
    }
    if (detected && !mine.triggered) {
        mine.triggered = true;
        EmitAudioEvent(SoundID::kMineWarning, 1.f, minePos.x, minePos.y, 10);
        mine.warningRemaining = mine.warningSeconds;
        (void)mineEntity;
    }
}

} // namespace

void RegisterHazardMotionRestoreSystem(flecs::world& world) {
    // Only entities slowed or pushed last frame carry a state, so match on it.
    flecs::query<VelocityComponent, HazardMotionState> qMotion =
        world.query_builder<VelocityComponent, HazardMotionState>().with<ActiveTag>().build();

    world.system("HazardMotionRestoreSystem").kind(PhaseMovement).run([qMotion](flecs::iter& it) {
        if (it.delta_time() <= 0.f)
            return;
        qMotion.each([](flecs::entity entity, VelocityComponent& velocity, HazardMotionState& state) {
            restorePreviousSlow(entity, velocity, state);
        });
    });
}
void RegisterHazardMovementSystem(flecs::world& world) {
    flecs::query<const TransformComponent, VelocityComponent> qMotion =
        world.query_builder<const TransformComponent, VelocityComponent>()
            .with<ActiveTag>()
            .without<BlackHoleHazard>()
            .without<ExplosionFxTag>()
            .without<DamageTextTag>()
            .build();
    flecs::query<TransformComponent, VelocityComponent, BlackHoleHazard> qBlackHoles =
        world.query_builder<TransformComponent, VelocityComponent, BlackHoleHazard>()
            .with<HazardTag>()
            .with<ActiveTag>()
            .build();
    flecs::query<TransformComponent, VelocityComponent, MineHazard> qMines =
        world.query_builder<TransformComponent, VelocityComponent, MineHazard>()
            .with<HazardTag>()
            .with<ActiveTag>()
            .build();
    flecs::query<TransformComponent, AsteroidHazard> qAsteroids =
        world.query_builder<TransformComponent, AsteroidHazard>().with<HazardTag>().with<ActiveTag>().build();
    flecs::query<const TransformComponent, const HitboxComponent, const HPComponent> qPlayers =
        world.query_builder<const TransformComponent, const HitboxComponent, const HPComponent>()
            .with<ActiveTag>()
            .with<PlayerTag>()
            .build();
    // Fast-path queries used when no BlackHoles are active on the field so we
    // never scan thousands of unaffected bullets/gems/enemies each frame.
    flecs::query<const TransformComponent, VelocityComponent, HazardSlowEffect> qSlowedMovers =
        world.query_builder<const TransformComponent, VelocityComponent, HazardSlowEffect>()
            .with<ActiveTag>()
            .without<BlackHoleHazard>()
            .without<ExplosionFxTag>()
            .without<DamageTextTag>()
            .build();
    flecs::query<const TransformComponent, VelocityComponent, HazardMotionState> qTrackedMoversNoSlow =
        world.query_builder<const TransformComponent, VelocityComponent, HazardMotionState>()
            .with<ActiveTag>()
            .without<HazardSlowEffect>()
            .without<BlackHoleHazard>()
            .without<ExplosionFxTag>()
            .without<DamageTextTag>()
            .build();
    flecs::query<VelocityComponent, const SpecialEnemyState> qSpecialMovers =
        world.query_builder<VelocityComponent, const SpecialEnemyState>().with<ActiveTag>().build();
    flecs::query<HazardSlowEffect> qSlowNoVel =
        world.query_builder<HazardSlowEffect>().with<ActiveTag>().without<VelocityComponent>().build();
    PickupPullQueries pickupPullQueries{
        world.query_builder<const TransformComponent, const HitboxComponent>()
            .with<HealthPickupTag>()
            .with<ActiveTag>()
            .without<VelocityComponent>()
            .build(),
        world.query_builder<const TransformComponent, const HitboxComponent>()
            .with<MagnetBoostTag>()
            .with<ActiveTag>()
            .without<VelocityComponent>()
            .build(),
        world.query_builder<const TransformComponent, const HitboxComponent>()
            .with<WeaponEntityTag>()
            .with<ActiveTag>()
            .without<VelocityComponent>()
            .build(),
    };

    world.system("HazardMovementSystem")
        .kind(PhaseMovement)
        .run([&world, qMotion, qBlackHoles, qMines, qAsteroids, qPlayers, qSlowedMovers, qTrackedMoversNoSlow,
              qSpecialMovers, qSlowNoVel, pickupPullQueries](flecs::iter& it) {
            const float dt = it.delta_time();
            if (dt <= 0.f)
                return;
            const bool frozen = IsTimeFrozen(world);
            const float worldDt = frozen ? 0.f : dt; // spawn timers wait
            bool spawnsHeld = frozen;
#ifdef SPACEVIVOR_DEVTOOL
            spawnsHeld = spawnsHeld || gDevToolStopDirector;
#endif
            const float spawnDt = spawnsHeld ? 0.f : dt;
            HazardSystemState& state = hazardState(world);
            state.asteroidReservationsThisFrame = 0;
            state.bossMineReservationsThisFrame = 0;
            state.enemyMineReservationsThisFrame = 0;
            state.blackHoleReservationsThisFrame = 0;
            state.playerBlackHoleReservationsThisFrame = 0;

            static thread_local std::vector<TransformComponent> players;
            static thread_local std::vector<PlayerSensorInfo> sensorPlayers;
            players.clear();
            sensorPlayers.clear();
            qPlayers.each([&](const TransformComponent& pos, const HitboxComponent& hb, const HPComponent& hp) {
                players.push_back(pos);
                sensorPlayers.push_back({pos.x, pos.y, EffectivePlayerHitboxRadius(hb.radius), hp.current > 0.f});
            });

            const auto& hazardCfg = gDataRegistry.getHazards();
            if (threatLevelNow() >= hazardCfg.asteroidUnlockLevel)
                state.asteroidSpawnRemaining -= spawnDt;
            if (!spawnsHeld && !players.empty() && state.asteroidSpawnRemaining <= 0.f &&
                threatLevelNow() >= hazardCfg.asteroidUnlockLevel &&
                countActiveHazards(world, PoolType::Asteroid) < asteroidCap()) {
                const size_t playerIndex =
                    static_cast<size_t>(randF(state.randomState) * static_cast<float>(players.size())) % players.size();
                const TransformComponent player = players[playerIndex];
                const float spawnAngle = randF(state.randomState) * kTwoPi;
                // Spawn beyond the actual camera rectangle, including the whole
                // asteroid and screen shake margin. Aim inward so rocks enter play.
                const auto& view = gCameraState;
                const float zoom = view.initialized ? std::max(.01f, view.camera.zoom)
                                                    : std::max(.01f, gDataRegistry.getCamera().zoom);
                const float halfW =
                    (view.initialized ? view.baseWidth : gDataRegistry.getCamera().baseWidth) * .5f / zoom;
                const float halfH =
                    (view.initialized ? view.baseHeight : gDataRegistry.getCamera().baseHeight) * .5f / zoom;
                const float cx = view.initialized ? view.camera.target.x : player.x;
                const float cy = view.initialized ? view.camera.target.y : player.y;
                const float margin = hazardCfg.asteroidSpawnMargin * gDataRegistry.worldSizeScale();
                const float dx = std::cos(spawnAngle), dy = std::sin(spawnAngle);
                const float distance = std::min((halfW + margin) / std::max(.0001f, std::abs(dx)),
                                                (halfH + margin) / std::max(.0001f, std::abs(dy)));
                const float x = cx + dx * distance, y = cy + dy * distance;
                const float direction = std::atan2(player.y - y, player.x - x) + randomRange(state, -.3f, .3f);
                const float speed = randomRange(state, hazardCfg.asteroidSpeedMin, hazardCfg.asteroidSpeedMax) *
                                    gDataRegistry.worldSpeedScale();
                spawnAsteroidInternal(world, x, y, direction, speed);
                state.asteroidSpawnRemaining =
                    randomRange(state, hazardCfg.asteroidSpawnMin, hazardCfg.asteroidSpawnMax);
            }

            if (threatLevelNow() >= hazardCfg.blackHoleUnlockLevel)
                state.blackHoleSpawnRemaining -= spawnDt;
            if (!spawnsHeld && !players.empty() && state.blackHoleSpawnRemaining <= 0.f &&
                threatLevelNow() >= hazardCfg.blackHoleUnlockLevel &&
                countBlackHolesOwnedBy(world, HazardOwner::Environment) < hazardCfg.blackHoleMaxCount) {
                const size_t playerIndex =
                    static_cast<size_t>(randF(state.randomState) * static_cast<float>(players.size())) % players.size();
                const TransformComponent player = players[playerIndex];
                const float angle = randF(state.randomState) * kTwoPi;
                const float distance =
                    randomRange(state, hazardCfg.blackHoleSpawnDistanceMin, hazardCfg.blackHoleSpawnDistanceMax);
                spawnBlackHoleInternal(world, player.x + std::cos(angle) * distance,
                                       player.y + std::sin(angle) * distance);
                state.blackHoleSpawnRemaining =
                    randomRange(state, hazardCfg.blackHoleSpawnMin, hazardCfg.blackHoleSpawnMax);
            }

            static thread_local std::vector<BlackHoleField> fields;
            fields.clear();
            qBlackHoles.each([&](flecs::entity holeEntity, TransformComponent& pos, VelocityComponent& velocity,
                                 BlackHoleHazard& hole) {
                if (IsFrozenFor(holeEntity))
                    return;
                if (hole.phase == BlackHolePhase::Exploded) {
                    hole.explosionRemaining -= dt;
                    if (hole.explosionRemaining <= 0.f)
                        releaseHazardEntity(world, holeEntity, PoolType::BlackHole);
                    return;
                }
                hole.ageSeconds += dt;
                if (hole.phase == BlackHolePhase::Growing && hole.ageSeconds >= hole.growthSeconds) {
                    hole.phase = BlackHolePhase::Warning;
                    EmitAudioEvent(SoundID::kBlackholeWarning, 1.f, pos.x, pos.y, 10);
                    hole.warningRemaining = hole.warningSeconds;
                } else if (hole.phase == BlackHolePhase::Warning) {
                    hole.warningRemaining -= dt;
                    if (hole.warningRemaining <= 0.f) {
                        hole.phase = BlackHolePhase::Exploded;
                        hole.effectPending = true;
                        hole.explosionRemaining = kBlackHoleBlastSeconds;
                    }
                }
                if (hole.phase != BlackHolePhase::Exploded) {
                    fields.push_back({pos.x, pos.y, blackHolePullRadius(hole), hole.maximumPullAcceleration,
                                      hole.owner == HazardOwner::Player, hole.bossPullFactor});
                }
                (void)velocity;
            });

            qMines.each(
                [&](flecs::entity mineEntity, TransformComponent& pos, VelocityComponent& velocity, MineHazard& mine) {
                    if (IsFrozenFor(mineEntity))
                        return;
                    if (mine.detonated) {
                        mine.effectRemaining -= dt;
                        if (mine.effectRemaining <= 0.f)
                            releaseHazardEntity(world, mineEntity, PoolType::Mine);
                        return;
                    }
                    mine.lifetimeRemaining -= dt;
                    if (mine.lifetimeRemaining <= 0.f) {
                        releaseHazardEntity(world, mineEntity, PoolType::Mine);
                        return;
                    }
                    mine.armingSeconds = std::max(0.f, mine.armingSeconds - dt);
                    if (mine.armingSeconds <= 0.f && !mine.triggered)
                        applyMineSensorQueries(sensorPlayers, mineEntity, mine, pos);
                    if (mine.triggered && !mine.detonated) {
                        mine.warningRemaining -= dt;
                        if (mine.warningRemaining <= 0.f) {
                            mine.detonated = true;
                            mine.effectPending = true;
                            mine.effectRemaining = 0.f;
                        }
                    }
                    (void)velocity;
                });

            qAsteroids.each([&](flecs::entity asteroid, TransformComponent&, AsteroidHazard& data) {
                if (IsFrozenFor(asteroid))
                    return;
                if (data.carrierId) {
                    auto owner = world.entity(data.carrierId);
                    const auto* special = owner.is_alive() ? owner.try_get<SpecialEnemyState>() : nullptr;
                    // `special` is tested first: it is null for a destroyed carrier, and has() on one crashes.
                    if (!special || !owner.has<ActiveTag>() || !special->carrying || special->rock != asteroid.id()) {
                        data.carrierId = 0;
                        asteroid.get_mut<VelocityComponent>() = {};
                    }
                }
                data.impactRemaining = std::max(0.f, data.impactRemaining - dt);
                if (data.breakRemaining > 0.f) {
                    data.breakRemaining -= dt;
                    if (data.breakRemaining <= 0.f)
                        releaseHazardEntity(world, asteroid, PoolType::Asteroid);
                    return;
                }
                data.lifetime -= dt;
                if (data.lifetime <= 0.f) {
                    data.breakRemaining = kAsteroidBreakSeconds;
                    asteroid.get_mut<VelocityComponent>() = {};
                }
            });

            auto processMover = [&](flecs::entity entity, const TransformComponent& pos, VelocityComponent& velocity) {
                if (entity.has<BlackHoleHazard>())
                    return;
                if (const auto* rock = entity.try_get<AsteroidHazard>(); rock && rock->carrierId)
                    return;
                if (const auto* special = entity.try_get<SpecialEnemyState>(); special && special->armed) {
                    velocity = {};
                    return;
                }
                // A frozen entity is neither pulled nor slowed down further.
                const float entityDt = frozen && IsFrozenFor(entity) ? 0.f : dt;
                float forceX = 0.f;
                float forceY = 0.f;
                for (const BlackHoleField& field : fields) {
                    if (entityDt == 0.f)
                        break;
                    if (field.playerOwned && !pulledByPlayerHole(entity))
                        continue;
                    const float dx = field.x - pos.x;
                    const float dy = field.y - pos.y;
                    const float distanceSq = lengthSquared(dx, dy);
                    if (distanceSq <= 1.f || distanceSq >= field.radius * field.radius)
                        continue;
                    const float distance = std::sqrt(distanceSq);
                    const float remaining = 1.f - distance / field.radius;
                    float acceleration = field.maxAcceleration * std::pow(remaining, .75f);
                    if (field.playerOwned && entity.has<BossTag>())
                        acceleration *= field.bossPullFactor;
                    forceX += dx / distance * acceleration;
                    forceY += dy / distance * acceleration;
                }
                const float forceSq = lengthSquared(forceX, forceY);
                if (forceSq > kMaxCombinedAcceleration * kMaxCombinedAcceleration) {
                    const float scale = kMaxCombinedAcceleration / std::sqrt(forceSq);
                    forceX *= scale;
                    forceY *= scale;
                }
                if (forceSq > 0.f &&
                    (entity.has<HealthPickupTag>() || entity.has<MagnetBoostTag>() || entity.has<WeaponEntityTag>())) {
                    entity.add<HazardPickupDrift>();
                }

                float multiplier = 1.f;
                if (HazardSlowEffect* slow = entity.try_get_mut<HazardSlowEffect>()) {
                    slow->remainingSeconds = std::max(0.f, slow->remainingSeconds - entityDt);
                    if (slow->remainingSeconds > 0.f)
                        multiplier = std::clamp(slow->multiplier, 0.1f, 1.f);
                    else
                        entity.remove<HazardSlowEffect>();
                }

                // Most entities (bullets, enemies, gems) have no slow or force. They need
                // no motion state, and adding one would move every entity to a new table.
                HazardMotionState* existing = entity.try_get_mut<HazardMotionState>();
                if (!existing && multiplier >= 0.999f && forceX == 0.f && forceY == 0.f &&
                    !entity.has<HazardPickupDrift>())
                    return;
                HazardMotionState& motion = existing ? *existing : entity.ensure<HazardMotionState>();

                const float inputX = velocity.vx;
                const float inputY = velocity.vy;
                if (!motion.hasActualVelocity) {
                    motion.actualVx = inputX;
                    motion.actualVy = inputY;
                    motion.hasActualVelocity = true;
                }
                const float forceDeltaX = forceX * entityDt;
                const float forceDeltaY = forceY * entityDt;
                velocity.vx = inputX * multiplier + forceDeltaX;
                velocity.vy = inputY * multiplier + forceDeltaY;
                motion.slowInputVx = inputX;
                motion.slowInputVy = inputY;
                motion.slowOutputVx = velocity.vx;
                motion.slowOutputVy = velocity.vy;
                motion.appliedForceVx = forceDeltaX;
                motion.appliedForceVy = forceDeltaY;
                motion.appliedSlowMultiplier = multiplier;
                motion.hasAppliedSlow = multiplier < 0.999f;

                if (entity.has<HazardPickupDrift>()) {
                    bool stillPulled = false;
                    for (const BlackHoleField& field : fields) {
                        if (field.playerOwned)
                            continue; // player holes never drag pickups
                        if (lengthSquared(field.x - pos.x, field.y - pos.y) < field.radius * field.radius) {
                            stillPulled = true;
                            break;
                        }
                    }
                    if (!stillPulled) {
                        velocity.vx *= std::exp(-6.f * entityDt);
                        velocity.vy *= std::exp(-6.f * entityDt);
                        if (lengthSquared(velocity.vx, velocity.vy) < 4.f) {
                            entity.remove<HazardPickupDrift>();
                            entity.remove<HazardSlowEffect>();
                            entity.remove<HazardMotionState>();
                            entity.remove<VelocityComponent>();
                        }
                    }
                }
            };

            if (!fields.empty()) {
                qMotion.each(processMover);
            } else {
                qSpecialMovers.each([](VelocityComponent& v, const SpecialEnemyState& s) {
                    if (s.armed)
                        v = {};
                });
                qSlowedMovers.each([&](flecs::entity entity, const TransformComponent& pos, VelocityComponent& velocity,
                                       HazardSlowEffect&) { processMover(entity, pos, velocity); });
                qTrackedMoversNoSlow.each([&](flecs::entity entity, const TransformComponent& pos,
                                              VelocityComponent& velocity,
                                              HazardMotionState&) { processMover(entity, pos, velocity); });
            }

            qSlowNoVel.each([dt = worldDt](flecs::entity entity, HazardSlowEffect& slow) {
                slow.remainingSeconds = std::max(0.f, slow.remainingSeconds - dt);
                if (slow.remainingSeconds <= 0.f)
                    entity.remove<HazardSlowEffect>();
            });

            applyPullToNewPickups(pickupPullQueries, fields, worldDt);
        });
}
float GetBlackHolePullRadius(const BlackHoleHazard& hole) {
    return blackHolePullRadius(hole);
}
