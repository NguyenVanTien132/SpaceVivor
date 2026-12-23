#pragma once

#include "flecs.h"

// Registers the collision system in PhaseCollision.
// Must run AFTER SpatialHashSystem (registered before this, same phase).
void RegisterCollisionSystem(flecs::world& world);
