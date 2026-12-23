#pragma once

#include "flecs.h"

// Gem magnet runs in PhaseMovement; collection and lifetime run in PhaseCombat.
void RegisterGemMagnetSystem(flecs::world& world);
void RegisterGemCollectionSystem(flecs::world& world);
void RegisterGemLifetimeSystem(flecs::world& world);
