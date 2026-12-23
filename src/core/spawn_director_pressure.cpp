#include "core/spawn_director.hpp"
#include "core/ecs_world.hpp"
#include "data/data_registry.hpp"
#include "render/camera_state.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/hazards.hpp"
#include "components/special_enemies.hpp"
#include "components/tags.hpp"
#include "core/spawn_placement.hpp"
#include "core/math_constants.hpp"

#include <algorithm>
#include <cmath>

namespace {
float pointSegmentDistance(float x, float y, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, len = dx * dx + dy * dy;
    const float t = len > 1e-6f ? std::clamp(((x - ax) * dx + (y - ay) * dy) / len, 0.f, 1.f) : 0.f;
    return std::hypot(x - ax - t * dx, y - ay - t * dy);
}
int directionSector(float dx, float dy) {
    return static_cast<int>((std::atan2(dy, dx) + kPI) * kPressureSectors / kTwoPi) % kPressureSectors;
}
} // namespace

void SpawnDirector::samplePressure() {
    hazardSectors_ = {};
    const float diameter = dataRegistry_->getPlayer().visualSize * 2.f;
    const float radius = diameter * dna_.pressureRadiusDiameters;
    float playerRadius = dataRegistry_->getPlayer().hitboxRadius;
    world_->query_builder<const HitboxComponent>().with<PlayerTag>().build().each(
        [&](const HitboxComponent& hb) { playerRadius = hb.radius; });
    float bodies = 0.f, projectiles = 0.f;
    auto hazard = [&](float x, float y, float r) {
        if (std::hypot(x - px_, y - py_) > radius + r)
            return;
        for (int i = 0; i < kPressureSectors; ++i) {
            const float angle = -kPI + (i + .5f) * kTwoPi / kPressureSectors;
            if (pointSegmentDistance(x, y, px_, py_, px_ + std::cos(angle) * radius, py_ + std::sin(angle) * radius) <=
                r + playerRadius)
                hazardSectors_[i] = 1.f;
        }
    };
    world_->query_builder<const TransformComponent>().with<EnemyTag>().with<ActiveTag>().build().each(
        [&](flecs::entity e, const TransformComponent& p) {
            const float distance = std::hypot(p.x - px_, p.y - py_);
            if (distance < radius)
                bodies += (e.has<BossTag>() ? dna_.pressureBossWeight : 1.f) * (1.f - distance / radius);
            if (const auto* s = e.try_get<SpecialEnemyState>(); s && s->armed)
                hazard(s->anchorX, s->anchorY, s->tuning.blastRadius * diameter);
        });
    world_->query_builder<const TransformComponent>().with<EnemyBulletTag>().with<ActiveTag>().build().each(
        [&](flecs::entity, const TransformComponent& p) {
            if (std::hypot(p.x - px_, p.y - py_) < radius)
                projectiles += dna_.pressureProjectileWeight;
        });
    world_->query_builder<const TransformComponent, const HitboxComponent>()
        .with<HazardTag>()
        .with<ActiveTag>()
        .build()
        .each([&](flecs::entity e, const TransformComponent& p, const HitboxComponent& h) {
            if (const auto* a = e.try_get<AsteroidHazard>(); a && a->integrity > 0 && a->breakRemaining <= 0)
                hazard(p.x, p.y, h.radius);
            if (const auto* m = e.try_get<MineHazard>(); m && m->owner != HazardOwner::Player && !m->detonated)
                hazard(p.x, p.y, m->triggered ? m->blastRadius : m->sensorRadius);
            if (const auto* b = e.try_get<BlackHoleHazard>();
                b && b->owner != HazardOwner::Player && b->phase != BlackHolePhase::Exploded)
                hazard(p.x, p.y, b->phase == BlackHolePhase::Warning ? b->blastRadius : b->maximumPullRadius);
        });
    if (const auto* state = world_->try_get<SpecialEnemyWorld>()) {
        for (const auto& b : state->bombs)
            if (!b.exploded)
                hazard(b.x, b.y, b.radius);
        for (const auto& trail : state->trails) {
            if (trail.age >= trail.lifetime)
                continue;
            const float distance = pointSegmentDistance(px_, py_, trail.x1, trail.y1, trail.x2, trail.y2);
            if (distance > radius + trail.radius)
                continue;
            for (int i = 0; i < kPressureSectors; ++i) {
                const float angle = -kPI + (i + .5f) * kTwoPi / kPressureSectors;
                for (float fraction : {0.f, .33f, .67f, 1.f})
                    if (pointSegmentDistance(px_ + std::cos(angle) * radius * fraction,
                                             py_ + std::sin(angle) * radius * fraction, trail.x1, trail.y1, trail.x2,
                                             trail.y2) <= trail.radius + playerRadius)
                        hazardSectors_[i] = 1.f;
            }
        }
    }
    float coverage = 0.f;
    for (float sector : hazardSectors_)
        coverage += sector;
    diagnostics_.pressure =
        bodies + std::min(dna_.pressureProjectileCap, projectiles) + coverage * dna_.pressureCoverageWeight;
}

bool SpawnDirector::pickSafeSpawnPoint(const SpawnPoolEntryData& entry, float speedMult, float& x, float& y) {
    const auto& enemy = dataRegistry_->getEnemy(entry.id);
    float bestScore = 1e30f;
    bool found = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        float sx, sy;
        pickSpawnPoint(sx, sy);
        const float zoom = std::max(.01f, cameraState_->camera.zoom);
        if (std::abs(sx - cameraState_->camera.target.x) < cameraState_->baseWidth * .5f / zoom + enemy.size &&
            std::abs(sy - cameraState_->camera.target.y) < cameraState_->baseHeight * .5f / zoom + enemy.size)
            continue;
        const float distance = std::hypot(sx - px_, sy - py_);
        const float approachSpeed =
            std::max(enemy.speed, enemy.movementType == "state_machine" ? enemy.dashSpeed : enemy.speed) * speedMult +
            std::hypot(pvx_, pvy_);
        const float dangerRange = enemy.fireCooldown > 0.f ? enemy.attackRange : enemy.hitboxRadius;
        float playerRadius = dataRegistry_->getPlayer().hitboxRadius;
        if (world_) {
            world_->query_builder<const HitboxComponent>().with<PlayerTag>().build().each(
                [&](const HitboxComponent& hb) { playerRadius = hb.radius; });
        }
        if (distance - dangerRange - playerRadius <
            approachSpeed * dna_.spawnReactionSeconds)
            continue;
        const float score = hazardSectors_[directionSector(sx - px_, sy - py_)];
        if (score < bestScore) {
            x = sx;
            y = sy;
            bestScore = score;
            found = true;
        }
    }
    return found;
}

void SpawnDirector::repositionFarEnemies() {
    if (!world_)
        return;

    float halfW = (cameraState_->baseWidth * 0.5f) / cameraState_->camera.zoom;
    float halfH = (cameraState_->baseHeight * 0.5f) / cameraState_->camera.zoom;
    float camDiag = sqrtf(halfW * halfW + halfH * halfH);
    float thresh = dna_.repoDistMult * camDiag;
    float thresh2 = thresh * thresh;

    world_->query_builder<TransformComponent>().with<EnemyTag>().with<ActiveTag>().without<BossTag>().build().each(
        [&](flecs::entity e, TransformComponent& pos) {
            float dx = pos.x - px_;
            float dy = pos.y - py_;
            if (dx * dx + dy * dy > thresh2) {
                auto* special = e.try_get_mut<SpecialEnemyState>();
                // Armed bombs are fixed hazards; relocating them creates a second threat.
                if (special && (special->armed || special->lunging))
                    return;
                // pickSpawnPoint already advances rng_ internally; no manual advance needed
                float nx, ny;
                pickSpawnPoint(nx, ny);
                const float moveX = nx - pos.x, moveY = ny - pos.y;
                if (special) {
                    if (special->rock) {
                        auto rock = world_->entity(special->rock);
                        if (rock.is_alive())
                            if (auto* a = rock.try_get_mut<AsteroidHazard>()) {
                                if (special->carrying && a->carrierId == e.id()) {
                                    if (auto* p = rock.try_get_mut<TransformComponent>()) {
                                        p->x += moveX;
                                        p->y += moveY;
                                    }
                                    if (auto* segment = rock.try_get_mut<MotionSegmentComponent>())
                                        *segment = {};
                                } else {
                                    special->rock = 0;
                                    special->carrying = false;
                                }
                            }
                    }
                    special->lastX = nx;
                    special->lastY = ny;
                    special->winding = false;
                    special->timer = 0.f;
                    special->cooldown = std::max(special->cooldown, .7f);
                }
                pos.x = nx;
                pos.y = ny;
                if (auto* v = e.try_get_mut<VelocityComponent>())
                    *v = {};
                if (auto* segment = e.try_get_mut<MotionSegmentComponent>())
                    *segment = {};
            }
        });
}
