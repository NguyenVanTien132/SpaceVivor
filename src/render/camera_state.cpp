#include "render/camera_state.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <rlgl.h>

CameraState gCameraState;

namespace {
constexpr int kWidthStep = 4; // Keep the camera centered on whole texels and preserve the vignette dither phase.
constexpr int kMaxRenderWidth = 1260; // 21:9 on the 540-texel game grid.
int s_failedWidth = 0;

std::int64_t RoundedClientWidth(int clientWidth, int clientHeight, int targetHeight) {
    const auto numerator = static_cast<std::int64_t>(clientWidth) * targetHeight;
    const auto bucket = static_cast<std::int64_t>(clientHeight) * kWidthStep;
    return ((numerator + bucket - 1) / bucket) * kWidthStep;
}

bool LoadCameraTargets(int width, int height, RenderTexture2D& world, RenderTexture2D& hud) {
    world = LoadRenderTexture(width, height);
    hud = LoadRenderTexture(width, height);
    if (!IsRenderTextureValid(world) || !IsRenderTextureValid(hud)) {
        std::cerr << "[CameraState] Failed to allocate render targets " << width << "x" << height << "\n";
        if (world.id)
            UnloadRenderTexture(world);
        if (hud.id)
            UnloadRenderTexture(hud);
        world = {};
        hud = {};
        return false;
    }

    SetTextureFilter(world.texture, TEXTURE_FILTER_POINT);
    SetTextureFilter(hud.texture, TEXTURE_FILTER_POINT);
    return true;
}
} // namespace

int CameraRenderWidth(int clientWidth, int clientHeight, int configuredWidth, int baseHeight, bool expandWidth) {
    if (!expandWidth || clientWidth <= 0 || clientHeight <= 0 || baseHeight <= 0 ||
        static_cast<std::int64_t>(clientWidth) * baseHeight <= static_cast<std::int64_t>(clientHeight) * configuredWidth)
        return configuredWidth;

    return std::max(configuredWidth, static_cast<int>(std::min<std::int64_t>(
                                         RoundedClientWidth(clientWidth, clientHeight, baseHeight), kMaxRenderWidth)));
}

Rectangle CameraRenderViewport(const CameraState& state, int clientWidth, int clientHeight) {
    if (clientWidth <= 0 || clientHeight <= 0 || state.baseWidth <= 0 || state.baseHeight <= 0)
        return {};

    const float heightScale = static_cast<float>(clientHeight) / state.baseHeight;
    // A target rounded up for this client can overhang by fewer than four texels.
    const bool coversClient = state.baseWidth > state.configuredWidth &&
                              state.baseWidth == RoundedClientWidth(clientWidth, clientHeight, state.baseHeight);
    const float scale = coversClient ? heightScale : std::min(static_cast<float>(clientWidth) / state.baseWidth, heightScale);
    const float width = state.baseWidth * scale;
    const float height = coversClient ? static_cast<float>(clientHeight) : state.baseHeight * scale;
    return {(clientWidth - width) * .5f, (clientHeight - height) * .5f, width, height};
}

void InitCameraState(int baseW, int baseH, float followSpeed, float zoom, float initialTargetX, float initialTargetY) {
    DestroyCameraState();
    s_failedWidth = 0;
    gCameraState.baseWidth = baseW;
    gCameraState.baseHeight = baseH;
    gCameraState.configuredWidth = baseW;
    gCameraState.followSpeed = followSpeed;

    // Keep the player centered in the render target.
    gCameraState.camera.offset = {baseW * 0.5f, baseH * 0.5f};
    gCameraState.camera.target = {initialTargetX, initialTargetY};
    gCameraState.camera.rotation = 0.f;
    gCameraState.camera.zoom = zoom;

    gCameraState.initialized = LoadCameraTargets(baseW, baseH, gCameraState.renderTarget, gCameraState.hudTarget);
}

void ResizeCameraTargets(int width) {
    auto& state = gCameraState;
    if (!state.initialized || width <= 0 || width == s_failedWidth)
        return;
    s_failedWidth = 0;
    if (width == state.baseWidth)
        return;

    rlDrawRenderBatchActive();
    RenderTexture2D world{}, hud{};
    if (!LoadCameraTargets(width, state.baseHeight, world, hud)) {
        s_failedWidth = width;
        return;
    }

    UnloadRenderTexture(state.renderTarget);
    UnloadRenderTexture(state.hudTarget);
    state.renderTarget = world;
    state.hudTarget = hud;
    state.baseWidth = width;
    state.camera.offset = {width * .5f, state.baseHeight * .5f};
}

void DestroyCameraState() {
    if (gCameraState.initialized) {
        UnloadRenderTexture(gCameraState.renderTarget);
        UnloadRenderTexture(gCameraState.hudTarget);
        gCameraState.renderTarget = {};
        gCameraState.hudTarget = {};
        gCameraState.initialized = false;
    }
}
