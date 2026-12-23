#include "systems/audio_system.hpp"
#include "systems/player_ability_system.hpp"

#include "components/ability_effects.hpp"
#include "components/bullet_effects.hpp"
#include "components/combat.hpp"
#include "components/input.hpp"
#include "components/player_ship.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/vfx.hpp"
#include "core/ecs_world.hpp"
#include "data/data_registry.hpp"
#include "systems/hazard_system.hpp"
#include "systems/suppression.hpp"

#include <algorithm>

float ShipAbilityCooldown(PlayerShipId id) {
    const ActiveAbilitiesData& abilities = gDataRegistry.getActiveAbilities();
    switch (id) {
    case PlayerShipId::Vanguard:
        return abilities.overclock.cooldown;
    case PlayerShipId::Lancer:
        return abilities.timeFreeze.cooldown;
    case PlayerShipId::Demolisher:
        return abilities.suppression.cooldown;
    default:
        return GetPlayerShipDefinition(id).abilityCooldown;
    }
}

void RegisterPlayerAbilitySystem(flecs::world& world) {
    flecs::query<const TransformComponent, const HPComponent, const PlayerShipSelection, PlayerAbilityState,
                 const InputComponent>
        qPlayers = world
                       .query_builder<const TransformComponent, const HPComponent, const PlayerShipSelection,
                                      PlayerAbilityState, const InputComponent>()
                       .with<PlayerTag>()
                       .with<ActiveTag>()
                       .build();

    world.system("PlayerAbilitySystem").kind(PhaseCombat).run([qPlayers](flecs::iter& it) {
        const float dt = it.delta_time();
        if (dt <= 0.f)
            return;
        qPlayers.each([&it, dt](flecs::entity player, const TransformComponent& position, const HPComponent& hp,
                                const PlayerShipSelection& selection, PlayerAbilityState& ability,
                                const InputComponent& input) {
            AdvancePlayerAbilityCooldown(ability, dt * CooldownTickScale(player));
            if (!CanActivatePlayerAbility(ability, hp.current > 0.f, input.abilityPressed, dt)) {
                return;
            }

            PlayerShipDefinition ship = GetPlayerShipDefinition(selection.id);
            flecs::world abilityWorld = it.world();
            bool activated = false;

            switch (ship.id) {
            case PlayerShipId::Vanguard: {
                const OverclockData& overclock = gDataRegistry.getActiveAbilities().overclock;
                ActiveAbilityEffects& effects = abilityWorld.ensure<ActiveAbilityEffects>();
                effects.overclockRemaining = overclock.duration;
                effects.overclockHaste = overclock.haste;
                StartPlayerAbilityEffect(ability, overclock.duration, overclock.cooldown);
                activated = true;
                break;
            }
            case PlayerShipId::Lancer: {
                const TimeFreezeData& freeze = gDataRegistry.getActiveAbilities().timeFreeze;
                abilityWorld.ensure<ActiveAbilityEffects>().freezeRemaining = freeze.duration;
                StartPlayerAbilityEffect(ability, freeze.duration, freeze.cooldown);
                activated = true;
                break;
            }
            case PlayerShipId::Demolisher: {
                const SuppressionData& suppression = gDataRegistry.getActiveAbilities().suppression;
                ActiveAbilityEffects& effects = abilityWorld.ensure<ActiveAbilityEffects>();
                effects.suppressRemaining = suppression.duration;
                effects.suppressBossRemaining = suppression.duration * suppression.bossDurationMult;
                BeginSuppression(abilityWorld, suppression.resumeGraceMin, suppression.resumeGraceMax);
                StartPlayerAbilityEffect(ability, suppression.duration, suppression.cooldown);
                activated = true;
                break;
            }
            }

            if (activated) {
                const SoundId cue = ship.id == PlayerShipId::Vanguard ? SoundID::kOverclock
                                    : ship.id == PlayerShipId::Lancer ? SoundID::kTimeFreeze
                                                                      : SoundID::kSuppression;
                EmitAudioEvent(cue, 1.f, position.x, position.y, 30);
            }
            (void)player;
        });
    });
}
