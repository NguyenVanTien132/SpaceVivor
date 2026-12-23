#pragma once
#include "flecs.h"

// View-only HUD rendered with raw Raylib.
// update() is called each frame from UpdateFrameUi(); Raylib BeginDrawing()
// is already open at that point.
class RaylibHud {
public:
    void setWorld(flecs::world* world);
    void update();

private:
    flecs::world* world_ = nullptr;
};

extern RaylibHud gRaylibHud;

// Reset per-run HUD display state (XP bar lerp). Call from ResetGameForNewRun().
void ResetRaylibHudState();

// Frees the HUD render texture. Call before CloseWindow().
void UnloadRaylibHud();
