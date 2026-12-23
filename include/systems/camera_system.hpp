#pragma once

#include "flecs.h"

// Registers the camera smooth-follow system in PhaseCameraUpdate.
void RegisterCameraSystem(flecs::world& world);
