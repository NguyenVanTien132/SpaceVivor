#pragma once

#include "raylib.h"

// Singleton owning the Camera2D and base-resolution render target.
// Written by CameraSystem each frame and read by RenderSystem.
// Must be initialised AFTER InitWindow() because the render texture needs an OpenGL context.
struct CameraState {
    Camera2D camera = {};
    RenderTexture2D renderTarget = {};
    // Same size as renderTarget, transparent; holds the screen overlays (including
    // the boss Noise fog) and the player's world HUD, composited over the world.
    RenderTexture2D hudTarget = {};
    int baseWidth = 1280;
    int baseHeight = 720;
    int configuredWidth = 1280;
    float followSpeed = 8.f;
    bool initialized = false;
};

extern CameraState gCameraState;

// Call once after InitWindow(). initialTargetX/Y = player world spawn position.
void InitCameraState(int baseW, int baseH, float followSpeed, float zoom, float initialTargetX, float initialTargetY);

int CameraRenderWidth(int clientWidth, int clientHeight, int configuredWidth, int baseHeight, bool expandWidth);
Rectangle CameraRenderViewport(const CameraState& state, int clientWidth, int clientHeight);
void ResizeCameraTargets(int width);

// Call before CloseWindow() to free the render texture.
void DestroyCameraState();
