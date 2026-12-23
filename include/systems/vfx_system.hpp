#pragma once

#include "flecs.h"
#include <cstdint>

// Register VFX update systems (FlashComponent decay, sprite cue lifetime,
// screen-shake camera offset).
void RegisterVFXSystem(flecs::world& world);

// Spawn a floating damage number at (x, y). When `crit` is true the text uses
// the configured crit color and peak scale (pop easing is applied at render time).
void SpawnDamageText(float x, float y, float amount, uint8_t r = 255, uint8_t g = 255, uint8_t b = 255,
                     bool crit = false);

// Reset per-run VFX state (RNG seed, sprite cues, hit-stop,
// screen-shake, player hit-flash). Call from ResetGameForNewRun().
void ResetVFXSystemState();

// Intentional presentation culling, distinct from failed pool allocations.
int SuppressedDamageTextCount();
