#include "systems/bullet_effect_system.hpp"
#include "core/ecs_world.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "components/player_ship.hpp"

void RegisterBulletEffectSystem(flecs::world& world) {

    // ExplosionFxSystem.
    // Ages transient explosion rings (bomb AOE); grows the
    // ring radius over lifetime and destroys the entity when it expires.
    flecs::query<ExplosionFx> qExplosion =
        world.query_builder<ExplosionFx>().with<ExplosionFxTag>().with<ActiveTag>().build();

    world.system("ExplosionFxSystem").kind(PhaseCombat).run([qExplosion](flecs::iter& it) {
        float dt = it.delta_time();
        qExplosion.each([dt](flecs::entity e, ExplosionFx& fx) {
            fx.age += dt;
            float k = fx.life > 0.f ? fx.age / fx.life : 1.f;
            if (k > 1.f)
                k = 1.f;
            fx.radius = fx.maxRadius * k;
            if (fx.age >= fx.life) {
                e.remove<ActiveTag>();
                e.destruct();
            }
        });
    });
}
