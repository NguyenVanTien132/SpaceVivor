#include "render/screen_fade.hpp"

#include <raylib.h>

namespace {
float gFadeAlpha = 0.f; // current overlay opacity (1 = black, 0 = clear)
float gFadeDuration = 0.35f;
int gFadeDirection = 0; // -1 = reveal scene, +1 = cover scene
} // namespace

void TriggerScreenFade(float duration) {
    gFadeDuration = (duration > 0.f) ? duration : 0.35f;
    gFadeAlpha = 1.f;
    gFadeDirection = -1;
}

void TriggerScreenFadeToBlack(float duration) {
    gFadeDuration = (duration > 0.f) ? duration : 0.35f;
    gFadeAlpha = 0.f;
    gFadeDirection = 1;
}

bool IsScreenFadeOpaque() {
    return gFadeAlpha >= 1.f;
}

void UpdateScreenFade(float dt) {
    if (gFadeDirection == 0)
        return;
    gFadeAlpha += static_cast<float>(gFadeDirection) * dt / gFadeDuration;
    if (gFadeAlpha <= 0.f) {
        gFadeAlpha = 0.f;
        gFadeDirection = 0;
    } else if (gFadeAlpha >= 1.f) {
        gFadeAlpha = 1.f;
        gFadeDirection = 0;
    }
}

void DrawScreenFade(int screenW, int screenH) {
    if (gFadeAlpha <= 0.f)
        return;
    const unsigned char a = static_cast<unsigned char>(gFadeAlpha * 255.f);
    DrawRectangle(0, 0, screenW, screenH, {0, 0, 0, a});
}

void ResetScreenFade() {
    gFadeAlpha = 0.f;
    gFadeDirection = 0;
}
