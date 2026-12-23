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
#include "core/spatial_hash.hpp"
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

void tickAsteroidCooldowns(AsteroidHazard& asteroid, float dt) {
    for (int i = 0; i < kHazardMaxTrackedTargets; ++i) {
        if (asteroid.targetIds[i] != 0) {
            asteroid.targetCooldowns[i] = std::max(0.f, asteroid.targetCooldowns[i] - dt);
            if (asteroid.targetCooldowns[i] <= 0.f)
                asteroid.targetIds[i] = 0;
        }
    }
}
bool asteroidCanHit(AsteroidHazard& asteroid, uint64_t targetId) {
    int existing = -1;
    for (int i = 0; i < kHazardMaxTrackedTargets; ++i) {
        if (asteroid.targetIds[i] == targetId) {
            existing = i;
            break;
        }
    }
    if (existing >= 0) {
        if (asteroid.targetCooldowns[existing] > 0.f)
            return false;
        asteroid.targetCooldowns[existing] = asteroid.targetCooldown;
        return true;
    }

    // Never evict a live cooldown. Under an extreme crowded contact, new
    // targets wait until a safe slot expires instead of allowing re-hit spam.
    for (int offset = 0; offset < kHazardMaxTrackedTargets; ++offset) {
        const uint32_t slot = (asteroid.replacementIndex + static_cast<uint32_t>(offset)) % kHazardMaxTrackedTargets;
        if (asteroid.targetIds[slot] == 0 || asteroid.targetCooldowns[slot] <= 0.f) {
            asteroid.targetIds[slot] = targetId;
            asteroid.targetCooldowns[slot] = asteroid.targetCooldown;
            asteroid.replacementIndex = (slot + 1) % kHazardMaxTrackedTargets;
            return true;
        }
    }
    return false;
}

} // namespace

namespace hazard_detail {

void updateAsteroidPairs(const AsteroidCombatQueries& queries) {
    struct RockEntry {
        flecs::entity entity;
        TransformComponent* pos;
        const HitboxComponent* hb;
        VelocityComponent* vel;
        AsteroidHazard* data;
    };
    static thread_local std::vector<RockEntry> rocks;
    rocks.clear();
    queries.pairs.each([&](flecs::entity e, TransformComponent& p, const HitboxComponent& hb, VelocityComponent& v,
                           AsteroidHazard& d) {
        if (d.carrierId || d.breakRemaining > 0.f || d.lifetime <= 0.f)
            return;
        rocks.push_back({e, &p, &hb, &v, &d});
    });
    for (size_t i = 0; i < rocks.size(); ++i)
        for (size_t j = i + 1; j < rocks.size(); ++j) {
            auto a = rocks[i].entity, b = rocks[j].entity;
            auto& ad = *rocks[i].data;
            auto& bd = *rocks[j].data;
            if (ad.breakRemaining > 0.f || bd.breakRemaining > 0.f || ad.lifetime <= 0.f || bd.lifetime <= 0.f)
                continue;
            auto& ap = *rocks[i].pos;
            auto& bp = *rocks[j].pos;
            auto& av = *rocks[i].vel;
            auto& bv = *rocks[j].vel;
            const float ar = rocks[i].hb->radius, br = rocks[j].hb->radius;
            const float dx = bp.x - ap.x, dy = bp.y - ap.y, r = ar + br;
            const float distSq = dx * dx + dy * dy;
            if (distSq > r * r)
                continue;
            const float d = std::sqrt(distSq);
            float nx = d > .001f ? dx / d : 1.f, ny = d > .001f ? dy / d : 0.f;
            if (d <= .001f) {
                const float rel = std::hypot(av.vx - bv.vx, av.vy - bv.vy);
                if (rel > .001f) {
                    nx = (av.vx - bv.vx) / rel;
                    ny = (av.vy - bv.vy) / rel;
                }
            }
            const float am = std::max(1.f, ar * ar), bm = std::max(1.f, br * br), total = am + bm;
            const float penetration = r - d, closing = (av.vx - bv.vx) * nx + (av.vy - bv.vy) * ny;
            ap.x -= nx * penetration * bm / total;
            ap.y -= ny * penetration * bm / total;
            bp.x += nx * penetration * am / total;
            bp.y += ny * penetration * am / total;
            if (closing <= .5f)
                continue;
            const float impulse = 1.35f * closing / (1 / am + 1 / bm);
            auto push = [&](flecs::entity e, VelocityComponent& v, float ix, float iy) {
                v.vx += ix;
                v.vy += iy;
                if (auto* m = e.try_get_mut<HazardMotionState>(); m && m->hasAppliedSlow) {
                    m->appliedForceVx += ix;
                    m->appliedForceVy += iy;
                    m->slowOutputVx = v.vx;
                    m->slowOutputVy = v.vy;
                }
            };
            push(a, av, -impulse * nx / am, -impulse * ny / am);
            push(b, bv, impulse * nx / bm, impulse * ny / bm);
            const float energy = (ad.damage + bd.damage) * .5f * (closing / 180.f) * (closing / 180.f) * 2.f;
            ad.integrity -= energy * bm / total;
            bd.integrity -= energy * am / total;
            const float ix = ap.x + nx * ar, iy = ap.y + ny * ar;
            for (auto* rock : {&ad, &bd}) {
                rock->impactRemaining = .20f;
                rock->impactX = ix;
                rock->impactY = iy;
                rock->impactNormalX = nx;
                rock->impactNormalY = ny;
                if (rock->integrity <= 0) {
                    rock->lifetime = 0;
                    rock->breakRemaining = kAsteroidBreakSeconds;
                }
            }
            EmitAudioEvent(SoundID::kBulletImpact, .55f, ix, iy, 180);
        }
}
void updateAsteroidContacts(flecs::world& world, const AsteroidCombatQueries& queries, float dt) {
    const HazardKillOutcome neutralRewardNoStats{false, true, true};
    static thread_local std::vector<flecs::entity_t> nearby;

    auto resolveContact = [&](flecs::entity asteroidEntity, const TransformComponent& asteroidPos,
                              const HitboxComponent& asteroidHitbox, AsteroidHazard& asteroid, flecs::entity target,
                              const TransformComponent& targetPos, const HitboxComponent& targetHitbox, HPComponent& hp,
                              bool isPlayer) {
        if (asteroid.breakRemaining > 0.f || hp.current <= 0.f)
            return;
        const float dx = targetPos.x - asteroidPos.x;
        const float dy = targetPos.y - asteroidPos.y;
        float targetRadius = isPlayer ? EffectivePlayerHitboxRadius(targetHitbox.radius) : targetHitbox.radius;
        const float touchRadius = targetRadius + asteroidHitbox.radius;
        if (asteroid.carrierId == target.id())
            return;
        const float distSq = lengthSquared(dx, dy);
        if (asteroid.launchOwner == target.id()) {
            if (distSq > touchRadius * touchRadius)
                asteroid.launchOwner = 0;
            else
                return;
        }
        if (distSq > touchRadius * touchRadius)
            return;
        auto* rockVelocity = asteroidEntity.try_get_mut<VelocityComponent>();
        auto* targetVelocity = target.try_get_mut<VelocityComponent>();
        if (!rockVelocity)
            return;
        const float distance = std::sqrt(distSq);
        float nx = distance > .001f ? dx / distance : 1.f;
        float ny = distance > .001f ? dy / distance : 0.f;
        const float tvx = targetVelocity ? targetVelocity->vx : 0.f;
        const float tvy = targetVelocity ? targetVelocity->vy : 0.f;
        if (distance <= .001f) {
            const float rel = std::hypot(rockVelocity->vx - tvx, rockVelocity->vy - tvy);
            if (rel > .001f) {
                nx = (rockVelocity->vx - tvx) / rel;
                ny = (rockVelocity->vy - tvy) / rel;
            }
        }
        const float rockMass = std::max(1.f, asteroidHitbox.radius * asteroidHitbox.radius);
        const float shipMass = std::max(1.f, targetHitbox.radius * targetHitbox.radius);
        const float totalMass = rockMass + shipMass;
        const float closing = (rockVelocity->vx - tvx) * nx + (rockVelocity->vy - tvy) * ny;
        const float penetration = std::max(0.f, touchRadius - distance);
        auto& rockPos = asteroidEntity.get_mut<TransformComponent>();
        auto& shipPos = target.get_mut<TransformComponent>();
        if (!asteroid.carrierId) {
            rockPos.x -= nx * penetration * shipMass / totalMass;
            rockPos.y -= ny * penetration * shipMass / totalMass;
        }
        shipPos.x += nx * penetration * rockMass / totalMass;
        shipPos.y += ny * penetration * rockMass / totalMass;
        if (closing <= .5f)
            return;
        const bool canDamage = asteroidCanHit(asteroid, target.id());
        const float impulse = 1.35f * closing / (1.f / rockMass + 1.f / shipMass);
        if (!asteroid.carrierId) {
            rockVelocity->vx -= impulse * nx / rockMass;
            rockVelocity->vy -= impulse * ny / rockMass;
        }
        if (auto* motion = asteroidEntity.try_get_mut<HazardMotionState>(); motion && motion->hasAppliedSlow) {
            motion->appliedForceVx -= impulse * nx / rockMass;
            motion->appliedForceVy -= impulse * ny / rockMass;
            motion->slowOutputVx = rockVelocity->vx;
            motion->slowOutputVy = rockVelocity->vy;
        }
        if (targetVelocity) {
            const float ix = impulse * nx / shipMass, iy = impulse * ny / shipMass;
            targetVelocity->vx += ix;
            targetVelocity->vy += iy;
            if (auto* motion = target.try_get_mut<HazardMotionState>(); motion && motion->hasAppliedSlow) {
                motion->appliedForceVx += ix;
                motion->appliedForceVy += iy;
                motion->slowOutputVx = targetVelocity->vx;
                motion->slowOutputVy = targetVelocity->vy;
            }
        }
        const float energy = asteroid.damage * (closing / 180.f) * (closing / 180.f) * 2.f;
        if (canDamage) {
            damageTarget(world, target,
                         std::min(gDataRegistry.getHazards().asteroidDamageCap, energy * rockMass / totalMass),
                         neutralRewardNoStats);
            asteroid.integrity -= energy * shipMass / totalMass;
        }
        asteroid.impactRemaining = .20f;
        EmitAudioEvent(SoundID::kBulletImpact, .65f, rockPos.x, rockPos.y, 180);
        asteroid.impactX = rockPos.x + nx * asteroidHitbox.radius;
        asteroid.impactY = rockPos.y + ny * asteroidHitbox.radius;
        asteroid.impactNormalX = nx;
        asteroid.impactNormalY = ny;
        if (asteroid.integrity <= 0.f) {
            asteroid.lifetime = 0.f;
            asteroid.breakRemaining = kAsteroidBreakSeconds;
        }
    };

    queries.asteroids.each([&](flecs::entity asteroidEntity, const TransformComponent& asteroidPos,
                               const HitboxComponent& asteroidHitbox, AsteroidHazard& asteroid) {
        if (asteroid.breakRemaining > 0.f || asteroid.lifetime <= 0.f)
            return;
        tickAsteroidCooldowns(asteroid, dt);

        // Check player directly (1 entity).
        queries.players.each([&](flecs::entity player, const TransformComponent& playerPos,
                                 const HitboxComponent& playerHb, HPComponent& playerHp) {
            resolveContact(asteroidEntity, asteroidPos, asteroidHitbox, asteroid, player, playerPos, playerHb, playerHp,
                           true);
        });
        if (asteroid.breakRemaining > 0.f)
            return;

        // Broad-phase enemies via gSpatialHash instead of O(asteroids * allEnemies).
        nearby.clear();
        gSpatialHash.query(asteroidPos.x, asteroidPos.y, asteroidHitbox.radius, nearby);
        for (flecs::entity_t eid : nearby) {
            if (asteroid.breakRemaining > 0.f)
                break;
            flecs::entity target = world.entity(eid);
            if (!target.is_alive() || !target.has<ActiveTag>() || !target.has<EnemyTag>())
                continue;
            const auto* tp = target.try_get<TransformComponent>();
            const auto* th = target.try_get<HitboxComponent>();
            auto* thp = target.try_get_mut<HPComponent>();
            if (!tp || !th || !thp)
                continue;
            resolveContact(asteroidEntity, asteroidPos, asteroidHitbox, asteroid, target, *tp, *th, *thp, false);
        }
    });
}

} // namespace hazard_detail
