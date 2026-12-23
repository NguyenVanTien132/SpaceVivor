#pragma once

#include "flecs.h"

// Registers the spatial-hash rebuild system in PhaseCollision.
// Must run before any system that queries gSpatialHash.
void RegisterSpatialHashSystem(flecs::world& world);
