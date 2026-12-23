#pragma once

#include "flecs.h"

void RegisterDebugSystem(flecs::world& world);
void RenderDebugOverlay(flecs::world& world);
bool IsDebugOverlayVisible();
void ShutdownDebugOverlay();

#ifdef SPACEVIVOR_DEVTOOL
// Dev-tool multiplier applied by the main ECS loop. It intentionally does not
// exist in release builds so soak/stress helpers cannot change shipped gameplay.
float GetDebugTimeScale();
#endif
