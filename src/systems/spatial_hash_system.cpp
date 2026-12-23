#include "systems/spatial_hash_system.hpp"
#include "core/ecs_world.hpp"
#include "core/spatial_hash.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"

void RegisterSpatialHashSystem(flecs::world& world) {
    // Pre-build the query once so it is not rebuilt every frame.
    //
    // Only enemies are inserted. Every consumer of the hash discards non-enemy
    // candidates immediately after querying — enemy separation
    // (collision_system), bullet hits and AOE (bullet_hit_system) and contact
    // damage (combat_system) all filter on EnemyTag. Inserting bullets, gems and
    // pickups only inflated per-query candidate counts; with a dense volley it
    // also made bullets each other's neighbours, which is quadratic in the
    // number of bullets sharing a cell. Boss and swarm minions both carry
    // EnemyTag, so they are still covered.
    flecs::query<const TransformComponent, const HitboxComponent> q =
        world.query_builder<const TransformComponent, const HitboxComponent>()
            .with<EnemyTag>()
            .with<ActiveTag>()
            .build();

    // Runs after crowd collision separation in PhaseCollision: clear the previous frame's data
    // and insert every active enemy that has a circle hitbox at its corrected position.
    // Subsequent PhaseCombat systems safely query this frame's single rebuilt hash.
    // An enemy spawned earlier in this step is still deferred; it is inserted from the next step on.
    world.system("SpatialHashSystem").kind(PhaseCollision).run([q](flecs::iter&) {
        gSpatialHash.clear();
        q.each([](flecs::entity e, const TransformComponent& pos, const HitboxComponent& hb) {
            gSpatialHash.insert(e.id(), pos.x, pos.y, hb.radius);
        });
    });
}
