#include "systems/ability_effects.hpp"
#include "systems/audio_system.hpp"
#include "systems/collector_system.hpp"
#include "components/collector.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/hazards.hpp"
#include "components/physics.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "data/data_registry.hpp"
#include "render/camera_state.hpp"
#include "render/sprite_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

void DropCollectorGems(flecs::entity collector, float x, float y) {
    auto* state = collector.try_get_mut<CollectorState>();
    if (!state)
        return;
    int i = 0;
    for (auto id : state->gems) {
        auto gem = collector.world().entity(id);
        if (!gem.is_alive())
            continue;
        const float angle = i++ * 2.399963f;
        gem.set<TransformComponent>({x + std::cos(angle) * 18.f, y + std::sin(angle) * 18.f})
            .set<VelocityComponent>({})
            .add<ActiveTag>();
        auto data = gem.get<GemData>();
        data.lifetime = std::max(data.lifetime, 30.f);
        gem.set<GemData>(data);
    }
    state->gems.clear();
}

namespace {
// Screen half-size in world units; the player can shoot anything inside it.
void viewHalfSize(float& halfW, float& halfH) {
    const auto& view = gCameraState;
    const float zoom =
        view.initialized ? std::max(.01f, view.camera.zoom) : std::max(.01f, gDataRegistry.getCamera().zoom);
    halfW = (view.initialized ? view.baseWidth : gDataRegistry.getCamera().baseWidth) * .5f / zoom;
    halfH = (view.initialized ? view.baseHeight : gDataRegistry.getCamera().baseHeight) * .5f / zoom;
}
} // namespace

void RegisterCollectorMovementSystem(flecs::world& world) {
    auto player =
        world.query_builder<const TransformComponent, const HPComponent>().with<PlayerTag>().with<ActiveTag>().build();
    auto gems = world.query_builder<const TransformComponent>()
                    .with<GemTag>()
                    .with<ActiveTag>()
                    .without<MagnetizedTag>()
                    .build();
    auto hazards = world.query_builder<const TransformComponent, const HitboxComponent>()
                       .with<HazardTag>()
                       .with<ActiveTag>()
                       .build();
    auto collectors = world
                          .query_builder<const TransformComponent, VelocityComponent, CollectorState, const HPComponent,
                                         const AIState>()
                          .with<ActiveTag>()
                          .build();
    world.system("CollectorMovement").kind(PhaseMovement).run([player, gems, hazards, collectors](flecs::iter& it) {
        if (IsTimeFrozen(it.world()))
            return;
        float px = 0, py = 0;
        bool alive = false;
        player.each([&](const TransformComponent& p, const HPComponent& hp) {
            px = p.x;
            py = p.y;
            alive = hp.current > 0;
        });
        static thread_local std::vector<flecs::entity_t> nearby;
        auto world = it.world();
        collectors.each([&](flecs::entity e, const TransformComponent& p, VelocityComponent& v, CollectorState& state,
                            const HPComponent& hp, const AIState& ai) {
            if (!alive || hp.current <= 0) {
                v = {};
                return;
            }
            if (IsSuppressedFor(e))
                return; // the AI chases it like any other enemy
            const float pd = std::hypot(p.x - px, p.y - py);
            // Flee once the player can see (and shoot) it, and keep fleeing until it is a
            // safe margin outside the screen; gems inside that zone are ignored so it never
            // turns back toward the player.
            float halfW, halfH;
            viewHalfSize(halfW, halfH);
            const float margin = 150.f * gDataRegistry.worldSizeScale();
            auto inZone = [&](float x, float y, float extra) {
                return std::abs(x - px) < halfW + extra && std::abs(y - py) < halfH + extra;
            };
            if (inZone(p.x, p.y, 0.f))
                state.fleeing = true;
            else if (!inZone(p.x, p.y, margin))
                state.fleeing = false;
            float dx = 0, dy = 0;
            if (state.fleeing) {
                dx = p.x - px;
                dy = p.y - py;
                if (pd < .01f)
                    dx = 1.f;
            } else {
                float best = 650.f * 650.f;
                gems.each([&](flecs::entity gem, const TransformComponent& g) {
                    if (!gem.has<ActiveTag>() || inZone(g.x, g.y, margin))
                        return;
                    const float gx = g.x - p.x, gy = g.y - p.y, d = gx * gx + gy * gy;
                    if (d < best) {
                        best = d;
                        dx = gx;
                        dy = gy;
                    }
                });
            }
            float length = std::hypot(dx, dy);
            if (length > .01f) {
                dx /= length;
                dy /= length;
            }
            // Short look-ahead avoidance; use SpatialHash for enemies and dedicated query for hazards.
            float ax = 0, ay = 0;
            const float lookX = p.x + dx * 65.f;
            const float lookY = p.y + dy * 65.f;
            auto avoidEntity = [&](flecs::entity other, const TransformComponent& op, const HitboxComponent& hit) {
                if (other == e)
                    return;
                if (const auto* ohp = other.try_get<HPComponent>(); ohp && ohp->current <= 0)
                    return;
                float radius = hit.radius + 65.f;
                if (const auto* hole = other.try_get<BlackHoleHazard>()) {
                    if (hole->phase == BlackHolePhase::Exploded)
                        return;
                    radius = hole->maximumPullRadius + 55.f;
                }
                if (const auto* mine = other.try_get<MineHazard>()) {
                    if (mine->detonated)
                        return;
                    radius = mine->blastRadius + 35.f;
                }
                const auto* ov = other.try_get<VelocityComponent>();
                const float ox = lookX - op.x - (ov ? ov->vx * .15f : 0.f);
                const float oy = lookY - op.y - (ov ? ov->vy * .15f : 0.f);
                const float distSq = ox * ox + oy * oy;
                if (distSq >= radius * radius)
                    return;
                const float distance = std::sqrt(distSq);
                const float strength = (1.f - distance / radius) * 2.5f;
                if (distance > .01f) {
                    ax += ox / distance * strength;
                    ay += oy / distance * strength;
                } else {
                    ax -= dy;
                    ay += dx;
                }
            };
            nearby.clear();
            gSpatialHash.query(lookX, lookY, 195.f, nearby);
            for (flecs::entity_t eid : nearby) {
                if (eid == e.id())
                    continue;
                flecs::entity other = world.entity(eid);
                if (!other.is_alive() || !other.has<ActiveTag>() || !other.has<EnemyTag>())
                    continue;
                const auto* op = other.try_get<TransformComponent>();
                const auto* oh = other.try_get<HitboxComponent>();
                if (op && oh)
                    avoidEntity(other, *op, *oh);
            }
            hazards.each([&](flecs::entity other, const TransformComponent& op, const HitboxComponent& hit) {
                avoidEntity(other, op, hit);
            });
            dx += ax;
            dy += ay;
            length = std::hypot(dx, dy);
            const float speed = ai.speed;
            const float vx = length > .01f ? dx / length * speed : 0.f;
            const float vy = length > .01f ? dy / length * speed : 0.f;
            const float blend = 1.f - std::exp(-10.f * it.delta_time());
            v.vx += (vx - v.vx) * blend;
            v.vy += (vy - v.vy) * blend;
        });
    });
}

void RegisterCollectorCombatSystem(flecs::world& world) {
    auto bosses =
        world.query_builder<const TransformComponent, const HPComponent>().with<BossTag>().with<ActiveTag>().build();
    auto collectors =
        world.query_builder<const TransformComponent, CollectorState, const HPComponent>().with<ActiveTag>().build();
    auto gems = world.query_builder<const TransformComponent, const GemData, const HitboxComponent>()
                    .with<GemTag>()
                    .with<ActiveTag>()
                    .without<MagnetizedTag>()
                    .build();
    auto player =
        world.query_builder<const TransformComponent, const HPComponent>().with<PlayerTag>().with<ActiveTag>().build();
    world.system("CollectorCombat").kind(PhaseCombat).run([bosses, collectors, gems, player](flecs::iter& it) {
        if (IsTimeFrozen(it.world()))
            return;
        bosses.each([&](flecs::entity boss, const TransformComponent& p, const HPComponent& hp) {
            if (hp.current <= 0 || hp.max <= 0 || hp.current > hp.max * .5f || IsSuppressedFor(boss))
                return;
            const auto* state = boss.try_get<BossCollectorState>();
            if (state && state->released)
                return;
            auto enemy = gPoolManager.acquire(PoolType::Enemy);
            if (!enemy.is_valid())
                return;
            const auto& data = gDataRegistry.getEnemy("collector");
            AIState ai{};
            ai.speed = data.speed;
            enemy.add<ActiveTag>()
                .set<CollectorState>({})
                .set<TransformComponent>({p.x + 65.f, p.y})
                .set<VelocityComponent>({})
                .set<HPComponent>({data.hp, data.hp})
                .set<HitboxComponent>({data.hitboxRadius})
                .set<AIState>(ai)
                .set<ContactDamageScale>({0.f})
                .set<RenderComponent>({data.size, data.colorR, data.colorG, data.colorB, data.colorA})
                .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::Collector)});
            boss.set<BossCollectorState>({true});
            EmitAudioEvent(SoundID::kCollectorSpawn, 1.f, p.x, p.y, 25);
        });
        float px = 0, py = 0;
        bool alive = false;
        player.each([&](const TransformComponent& p, const HPComponent& hp) {
            px = p.x;
            py = p.y;
            alive = hp.current > 0;
        });
        if (!alive)
            return;
        collectors.each([&](flecs::entity e, const TransformComponent& p, CollectorState& state,
                            const HPComponent& hp) {
            if (hp.current <= 0 || state.fleeing || IsSuppressedFor(e))
                return;
            const float basePlayerRange = gDataRegistry.getPlayer().gemCollectionRadius;
            gems.each([&](flecs::entity gem, const TransformComponent& g, const GemData& data,
                          const HitboxComponent& hit) {
                if (!gem.has<ActiveTag>() || data.lifetime <= 0)
                    return;
                const float cRange = 20.f + hit.radius;
                const float cdx = g.x - p.x, cdy = g.y - p.y;
                if (cdx * cdx + cdy * cdy > cRange * cRange)
                    return;
                const float playerRange = basePlayerRange + hit.radius;
                const float pdx = g.x - px, pdy = g.y - py;
                if (pdx * pdx + pdy * pdy <= playerRange * playerRange)
                    return;
                state.gems.push_back(gem.id());
                gem.remove<ActiveTag>().remove<HazardMotionState>().remove<HazardSlowEffect>().set<VelocityComponent>(
                    {});
            });
        });
    });
}
