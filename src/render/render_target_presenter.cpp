#include "render/render_helpers.hpp"

#include "render/camera_state.hpp"

#include <raylib.h>

void PresentRenderTarget(int bw, int bh) {
    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();
    const Rectangle dst = CameraRenderViewport(gCameraState, sw, sh);
    if (dst.width <= 0.f || dst.height <= 0.f)
        return;

    const Rectangle src = {0.f, 0.f, static_cast<float>(bw), -static_cast<float>(bh)};
    DrawTexturePro(gCameraState.renderTarget.texture, src, dst, {0.f, 0.f}, 0.f, WHITE);
    // HUD layer accumulated its colour already multiplied by alpha, so composite premultiplied.
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    DrawTexturePro(gCameraState.hudTarget.texture, src, dst, {0.f, 0.f}, 0.f, WHITE);
    EndBlendMode();
}
