#pragma once

#include "flecs.h"

void ResetGameForNewRun(flecs::world& world);
void ClearMapState(flecs::world& world);
void ResetGameplayRngForNewRun();
