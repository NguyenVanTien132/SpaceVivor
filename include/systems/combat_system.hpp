#pragma once

#include "flecs.h"
#include <cstdint>

// Handles contact damage, death detection, and gem drops.
void RegisterCombatSystem(flecs::world& world);

// Resets per-run contact-damage cadence. Call on game restart.
void ResetCombatSystemState(uint64_t seed = 111222333444555666ULL);
