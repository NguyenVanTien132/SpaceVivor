#pragma once
#include "core/ecs_world.hpp"
#include <string>

namespace AssetLoader {
void Initialize(flecs::world& world);
bool Tick(flecs::world& world); // Returns true when loading is complete
bool HasFailed();
float GetProgress();         // Returns progress from 0.0f to 1.0f
} // namespace AssetLoader
