#pragma once
#include "flecs.h"

// Registers the active bullet effect systems:
//   ExplosionFxSystem        - ages transient AOE rings
void RegisterBulletEffectSystem(flecs::world& world);
