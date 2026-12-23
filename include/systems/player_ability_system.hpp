#pragma once

#include "components/player_ship.hpp"
#include "flecs.h"

// Registers the player ship's active ability and temporary decoy lifetime
// processing in PhaseCombat.
void RegisterPlayerAbilitySystem(flecs::world& world);

// Cooldown shown in the HUD and menu; data-driven for ships with timed abilities.
float ShipAbilityCooldown(PlayerShipId id);
