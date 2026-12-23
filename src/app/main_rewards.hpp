#pragma once

#include "flecs.h"

void handlePostMatchReward(flecs::world& world);
void flushPendingPostMatchReward(flecs::world& world);
