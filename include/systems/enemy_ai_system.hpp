#pragma once

#include "components/gameplay.hpp"
#include "flecs.h"

// Registers the enemy AI movement system in PhaseMovement.
// Must run AFTER PlayerMovementSystem (so player velocity is current)
// and BEFORE the generic MovementSystem (so positions are integrated after).
void RegisterEnemyAISystem(flecs::world& world);

// Ends a Gamma telegraph and restores the hull tint.
void ClearRangedTelegraph(flecs::entity e, AIState& ai);
