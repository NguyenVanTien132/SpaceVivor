#pragma once
#include <flecs.h>

void RegisterCollectorMovementSystem(flecs::world& world);
void RegisterCollectorCombatSystem(flecs::world& world);
void DropCollectorGems(flecs::entity collector, float x, float y);
