#include "systems/movement_system.hpp"
#include "core/ecs_world.hpp"
#include "systems/ability_effects.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/hazards.hpp"

void RegisterMovementSystem(flecs::world& world) {
    // fetch delta_time once per frame instead of per-entity. Build the
    // query once and drive it from .run() so dt isn't re-fetched inside each().
    flecs::query<TransformComponent, const VelocityComponent> q =
        world.query_builder<TransformComponent, const VelocityComponent>().with<ActiveTag>().build();

    world.system("MovementSystem").kind(PhaseMovement).run([q](flecs::iter& it) {
        float dt = it.delta_time();
        const bool frozen = IsTimeFrozen(it.world());
        q.each([dt, frozen](flecs::entity e, TransformComponent& pos, const VelocityComponent& vel) {
            if (const auto* rock = e.try_get<AsteroidHazard>(); rock && rock->carrierId)
                return;
            if (auto* segment = e.try_get_mut<MotionSegmentComponent>())
                *segment = {pos.x, pos.y, true};
            if (frozen && IsFrozenFor(e))
                return; // swept contacts degrade to point tests
            pos.x += vel.vx * dt;
            pos.y += vel.vy * dt;
        });
    });
}
