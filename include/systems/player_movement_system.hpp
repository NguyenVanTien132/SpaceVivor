#pragma once

#include "flecs.h"

// Registers the player-specific movement system in PhaseMovement.
// Must run before the generic MovementSystem so velocity is set before
// position is integrated.
void RegisterPlayerMovementSystem(flecs::world& world);
