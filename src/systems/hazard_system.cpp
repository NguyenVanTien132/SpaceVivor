#include "hazard_internal.hpp"
#include "systems/ability_effects.hpp"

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

void RegisterHazardCombatSystem(flecs::world& world) {
    flecs::query<TransformComponent, MineHazard> qMines =
        world.query_builder<TransformComponent, MineHazard>().with<HazardTag>().with<ActiveTag>().build();
    flecs::query<TransformComponent, BlackHoleHazard> qBlackHoles =
        world.query_builder<TransformComponent, BlackHoleHazard>().with<HazardTag>().with<ActiveTag>().build();
    AsteroidCombatQueries asteroidQueries{
        world.query_builder<TransformComponent, const HitboxComponent, VelocityComponent, AsteroidHazard>()
            .with<HazardTag>()
            .with<ActiveTag>()
            .build(),
        world.query_builder<const TransformComponent, const HitboxComponent, AsteroidHazard>()
            .with<HazardTag>()
            .with<ActiveTag>()
            .build(),
        world.query_builder<const TransformComponent, const HitboxComponent, HPComponent>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build(),
    };

    world.system("HazardCombatSystem")
        .kind(PhaseCombat)
        .run([&world, qMines, qBlackHoles, asteroidQueries](flecs::iter& it) {
            if (it.delta_time() <= 0.f)
                return;
            qMines.each([&](flecs::entity mineEntity, TransformComponent& position, MineHazard& mine) {
                if (IsFrozenFor(mineEntity))
                    return;
                processMineExplosion(world, mineEntity, mine, position);
            });
            qBlackHoles.each([&](flecs::entity holeEntity, TransformComponent& position, BlackHoleHazard& hole) {
                if (IsFrozenFor(holeEntity))
                    return;
                processBlackHoleExplosion(world, hole, position);
            });
            updateAsteroidPairs(asteroidQueries);
            updateAsteroidContacts(world, asteroidQueries, it.delta_time());
        });
}
