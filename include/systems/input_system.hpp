#pragma once

#include "flecs.h"

// Registers the ECS input system in PhaseInput.
// The system writes InputManager state → InputComponent on the player entity.
void RegisterInputSystem(flecs::world& world);
