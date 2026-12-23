#pragma once

#include "flecs.h"
#include <raylib.h>

// Additive colour laid over a hull sprite to show hit flash, status effects
// and attack wind-up. One highest-priority cue per entity; a == 0 means none.
// Priority: hit flash, wind-up, time freeze, suppression, slow, mutation.
Color HullOverlay(flecs::entity entity);

// Soft additive glow behind the player ship while a beneficial effect is
// active (Overclock, Time Freeze, dash i-frames) or just received (pickup, level-up).
void DrawPlayerAura(flecs::entity player, Vector2 center, float size);
