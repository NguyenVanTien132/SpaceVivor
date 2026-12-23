#pragma once

// Shared by the SpawnDirector translation units (spawn_director*.cpp); not part of the public API.

#include <raylib.h>

#include <flecs.h>

#include "data/data_registry.hpp"

// Tint for an archetype, read from enemies.json. Single source so a telegraph
// flash can restore the real colour.
Color EnemyColor(const EnemyData& d);

// Expected damage per second of the player's current loadout; scales boss and
// regular-enemy HP.
float ComputeCurrentPlayerDps(flecs::world& world, const DataRegistry& registry);
