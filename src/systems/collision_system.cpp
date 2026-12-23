#include "systems/collision_system.hpp"
#include "core/ecs_world.hpp"
#include "systems/ability_effects.hpp"
#include "core/spatial_hash.hpp"
#include "data/data_registry.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"
#include "components/special_enemies.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

void RegisterCollisionSystem(flecs::world& world) {
    auto q =
        world.query_builder<TransformComponent, const HitboxComponent>().with<EnemyTag>().with<ActiveTag>().build();

    struct SepBody {
        flecs::entity entity;
        flecs::entity_t id = 0;
        float x = 0.f;
        float y = 0.f;
        float radius = 0.f;
        float mass = 1.f;
        bool isBoss = false;
        bool isHollow = false;
        bool armed = false;
        bool participates = false;
    };
    struct Move {
        size_t bodyIdx = 0;
        float dx = 0.f;
        float dy = 0.f;
    };
    // Where a body stood when gSpatialHash was last built, by entity slot like slotToBody.
    struct HashedPos {
        flecs::entity_t id = 0;
        float x = 0.f;
        float y = 0.f;
    };
    struct Scratch {
        std::vector<SepBody> bodies;
        std::vector<int32_t> slotToBody;
        std::vector<HashedPos> hashedPos;
        std::vector<uint32_t> touchedSlots;
        std::vector<size_t> bossIndices;
        std::vector<Move> moves;
        std::vector<flecs::entity_t> nearby;
    };
    auto scratch = std::make_shared<Scratch>();

    // AI owns steering velocity; integration has already run. Resolve overlap
    // in positions without injecting persistent speed into the controller.
    world.system("EnemyCrowdSeparation").kind(PhaseCollision).run([q, scratch](flecs::iter& it) {
        const float dt = it.delta_time();
        if (dt <= 0.f || IsTimeFrozen(it.world()))
            return;

        auto& bodies = scratch->bodies;
        auto& slotToBody = scratch->slotToBody;
        auto& hashedPos = scratch->hashedPos;
        auto& touchedSlots = scratch->touchedSlots;
        auto& bossIndices = scratch->bossIndices;
        auto& moves = scratch->moves;
        auto& nearby = scratch->nearby;

        for (uint32_t slot : touchedSlots)
            slotToBody[slot] = -1;
        touchedSlots.clear();
        bodies.clear();
        bossIndices.clear();
        moves.clear();

        float maxRegularRadius = 0.f;
        float maxRadius = 0.f;
        // SpatialHashSystem rebuilds gSpatialHash after this system, so the queries below read the
        // cells of the previous step. A neighbour that has moved since then still sits in its old
        // cells; widening each query by the farthest any body has moved keeps it a candidate.
        // A jump of more than one cell (the director repositions far enemies) is left out, so it
        // cannot widen every query: that body is found one step later, like a new spawn.
        // So is a gap the body could not have covered itself: the pool hands a released slot, id
        // included, to the next enemy, and the position remembered for it belongs to the old owner.
        const float maxTrackedMoveSq = gSpatialHash.cellSize() * gSpatialHash.cellSize();
        const float cap = 240.f * dt;
        float maxMovedSq = 0.f;

        // Pass 1: snapshot every active enemy into a flat cache-friendly array
        // so the inner separation loop never calls world().entity() / has<>() / try_get<>().
        q.each([&](flecs::entity e, const TransformComponent& p, const HitboxComponent& h) {
            const bool isBoss = e.has<BossTag>();
            const bool participates = isBoss || e.has<SeparationForceComponent>();
            if (!participates)
                return;
            const auto* special = e.try_get<SpecialEnemyState>();
            const bool armed = special && special->armed;
            const bool isHollow = e.has<HollowTag>();
            const size_t bodyIdx = bodies.size();
            const flecs::entity_t eid = e.id();
            bodies.push_back({e, eid, p.x, p.y, h.radius, std::max(1.f, h.radius * h.radius), isBoss, isHollow, armed,
                              participates});
            const uint32_t slot = static_cast<uint32_t>(eid);
            if (slot >= slotToBody.size())
                slotToBody.resize(slot + 256u, -1);
            slotToBody[slot] = static_cast<int32_t>(bodyIdx);
            touchedSlots.push_back(slot);
            if (slot < hashedPos.size() && hashedPos[slot].id == eid) {
                const float mx = p.x - hashedPos[slot].x;
                const float my = p.y - hashedPos[slot].y;
                const float movedSq = mx * mx + my * my;
                // Only a body that would raise the maximum needs its speed looked up.
                if (movedSq > maxMovedSq && movedSq <= maxTrackedMoveSq) {
                    const auto* v = e.try_get<VelocityComponent>();
                    const float speed = v ? std::sqrt(v->vx * v->vx + v->vy * v->vy) : 0.f;
                    // Twice its own step plus the largest push of this system, as slack for other movers.
                    const float reach = 2.f * speed * dt + cap;
                    if (movedSq <= reach * reach)
                        maxMovedSq = movedSq;
                }
            }

            maxRadius = std::max(maxRadius, h.radius);
            if (isBoss)
                bossIndices.push_back(bodyIdx);
            else
                maxRegularRadius = std::max(maxRegularRadius, h.radius);
        });

        // The hash is built from the positions this system leaves behind.
        const auto rememberHashedPositions = [&bodies, &hashedPos] {
            for (const SepBody& b : bodies) {
                const uint32_t slot = static_cast<uint32_t>(b.id);
                if (slot >= hashedPos.size())
                    hashedPos.resize(slot + 256u);
                hashedPos[slot] = {b.id, b.x, b.y};
            }
        };

        if (bodies.size() < 2) {
            rememberHashedPositions();
            return;
        }
        const float maxMoved = std::sqrt(maxMovedSq);

        const float relax = 1.f - std::exp(-gDataRegistry.getPhysics().enemySeparationStrength * .08f * dt);
        const float capSq = cap * cap;

        auto accumulatePair = [](const SepBody& a, const SepBody& b, float& fx, float& fy, int& count) {
            if ((b.isHollow && !a.isBoss) || (a.isHollow && !b.isBoss))
                return;
            float dx = a.x - b.x;
            float dy = a.y - b.y;
            const float desired = (a.radius + b.radius) * 1.45f;
            const float distSq = dx * dx + dy * dy;
            if (distSq >= desired * desired)
                return;
            float distance;
            if (distSq < 1e-6f) {
                const auto low = std::min(a.id, b.id), high = std::max(a.id, b.id);
                const float angle = float((low * 31 + high * 17) % 6283) * .001f;
                const float sign = a.id < b.id ? 1.f : -1.f;
                dx = std::cos(angle) * sign;
                dy = std::sin(angle) * sign;
                distance = 0.f;
            } else {
                distance = std::sqrt(distSq);
                const float invDist = 1.f / distance;
                dx *= invDist;
                dy *= invDist;
            }
            const float share = (a.isBoss || b.isBoss) ? (b.mass / (a.mass + b.mass)) : .5f;
            const float push = (desired - distance) * share;
            fx += dx * push;
            fy += dy * push;
            ++count;
        };

        for (size_t i = 0; i < bodies.size(); ++i) {
            const SepBody& a = bodies[i];
            if (a.armed)
                continue;

            float fx = 0.f, fy = 0.f;
            int count = 0;

            // Regular enemies query using maxRegularRadius so spawning a large Boss
            // does not bloat every regular enemy's broadphase query radius by 4-10x.
            const float queryPeerRadius = a.isBoss ? maxRadius : maxRegularRadius;
            nearby.clear();
            gSpatialHash.query(a.x, a.y, (a.radius + queryPeerRadius) * 1.45f + maxMoved, nearby);

            for (flecs::entity_t id : nearby) {
                if (id == a.id)
                    continue;
                const uint32_t slot = static_cast<uint32_t>(id);
                if (slot >= slotToBody.size())
                    continue;
                const int32_t bIdx = slotToBody[slot];
                if (bIdx < 0)
                    continue;
                const SepBody& b = bodies[static_cast<size_t>(bIdx)];
                if (b.id != id)
                    continue;
                // Regular enemies resolve bosses in the dedicated direct pass below
                // so a boss is never missed or double-counted.
                if (!a.isBoss && b.isBoss)
                    continue;
                accumulatePair(a, b, fx, fy, count);
            }

            if (!a.isBoss) {
                for (size_t bossIdx : bossIndices) {
                    if (bossIdx == i)
                        continue;
                    accumulatePair(a, bodies[bossIdx], fx, fy, count);
                }
            }

            if (count > 0) {
                // Sum, not mean: the push must grow with the crowd, or the pile keeps compressing.
                fx *= relax;
                fy *= relax;
                const float lenSq = fx * fx + fy * fy;
                if (lenSq > capSq) {
                    const float clampScale = cap / std::sqrt(lenSq);
                    fx *= clampScale;
                    fy *= clampScale;
                }
                moves.push_back({i, fx, fy});
            }
        }

        // All corrections use the same pre-solve positions (Jacobi update).
        for (const auto& m : moves) {
            SepBody& body = bodies[m.bodyIdx];
            auto& p = body.entity.get_mut<TransformComponent>();
            p.x += m.dx;
            p.y += m.dy;
            body.x = p.x;
            body.y = p.y;
        }
        rememberHashedPositions();
    });
}
