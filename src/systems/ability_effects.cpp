#include "systems/ability_effects.hpp"

#include "components/ability_effects.hpp"
#include "components/hazards.hpp"
#include "components/player_ship.hpp"
#include "components/tags.hpp"
#include "core/ecs_world.hpp"

#include <algorithm>

namespace {
float remaining(const flecs::world& world, float ActiveAbilityEffects::* field) {
    const ActiveAbilityEffects* effects = world.try_get<ActiveAbilityEffects>();
    return effects ? effects->*field : 0.f;
}
} // namespace

float OverclockHaste(const flecs::world& world) {
    const ActiveAbilityEffects* effects = world.try_get<ActiveAbilityEffects>();
    return effects && effects->overclockRemaining > 0.f ? std::max(1.f, effects->overclockHaste) : 1.f;
}

bool IsTimeFrozen(const flecs::world& world) {
    return remaining(world, &ActiveAbilityEffects::freezeRemaining) > 0.f;
}

bool IsSuppressedFor(flecs::entity entity) {
    return remaining(entity.world(), entity.has<BossTag>() ? &ActiveAbilityEffects::suppressBossRemaining
                                                           : &ActiveAbilityEffects::suppressRemaining) > 0.f;
}

bool IsFrozenFor(flecs::entity entity) {
    if (!IsTimeFrozen(entity.world()))
        return false;
    if (entity.has<PlayerTag>() || entity.has<BulletTag>() || entity.has<GemTag>() || entity.has<ExplosionFxTag>())
        return false;
    if (const BlackHoleHazard* hole = entity.try_get<BlackHoleHazard>())
        return hole->owner != HazardOwner::Player;
    return true;
}

void RegisterAbilityEffectTickSystem(flecs::world& world) {
    world.ensure<ActiveAbilityEffects>();
    flecs::query<PlayerAbilityState> qPlayers =
        world.query_builder<PlayerAbilityState>().with<PlayerTag>().with<ActiveTag>().build();

    world.system("AbilityEffectTickSystem").kind(PhaseInput).run([qPlayers](flecs::iter& it) {
        const float dt = it.delta_time();
        if (dt <= 0.f)
            return;
        ActiveAbilityEffects& effects = it.world().ensure<ActiveAbilityEffects>();
        effects.overclockRemaining = std::max(0.f, effects.overclockRemaining - dt);
        effects.freezeRemaining = std::max(0.f, effects.freezeRemaining - dt);
        effects.suppressRemaining = std::max(0.f, effects.suppressRemaining - dt);
        effects.suppressBossRemaining = std::max(0.f, effects.suppressBossRemaining - dt);
        qPlayers.each([dt](PlayerAbilityState& ability) { TickPlayerAbilityActive(ability, dt); });
    });
}
