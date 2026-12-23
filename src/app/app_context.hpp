#pragma once

#include "flecs.h"

struct AppContext {
    flecs::world world;
    int ramFrameCounter = 0;
};
