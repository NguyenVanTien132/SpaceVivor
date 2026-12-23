#pragma once

#include "flecs.h"

// Ticks ActiveAbilityEffects and the player's active-ability clock in PhaseInput
// (before movement). A paused world (dt == 0) leaves every timer untouched.
void RegisterAbilityEffectTickSystem(flecs::world& world);

// Weapon cooldown tick multiplier; 1 when Overclock is not active.
float OverclockHaste(const flecs::world& world);
bool IsTimeFrozen(const flecs::world& world);
// Bosses follow suppressBossRemaining, everything else suppressRemaining.
bool IsSuppressedFor(flecs::entity entity);

// True when Time Freeze currently stops this entity. The player, player bullets,
// gems, explosion FX and player-owned hazards are never frozen.
bool IsFrozenFor(flecs::entity entity);
