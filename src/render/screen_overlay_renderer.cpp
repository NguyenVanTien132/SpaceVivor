#include "render/render_helpers.hpp"
#include "render/display_canvas.hpp"
#include "render/sprite_renderer.hpp"
#include "systems/screen_noise.hpp"

#include <algorithm>
#include <cmath>
#include <raylib.h>

// File-scope timers (moved from local statics for reset on game restart).
static float s_vignetteTime = 0.f;
static float s_bossWarnPhase = 0.f;

// Baked 4-band dither vignette (white pixels), tinted per effect: the centre stays clear.
static void DrawVignette(Color tint, int overlayWidth) {
    static Texture2D vignette{};
    if (!vignette.id)
        vignette = GetPixelVfx("vfx_vignette");
    if (!vignette.id || !tint.a)
        return;

    const int extraWidth = overlayWidth - vignette.width;
    if (extraWidth <= 0) {
        DrawTexture(vignette, 0, 0, tint);
        return;
    }

    const float halfWidth = vignette.width * .5f;
    const float height = static_cast<float>(vignette.height);
    DrawTextureRec(vignette, {0.f, 0.f, halfWidth, height}, {0.f, 0.f}, tint);
    // Repeat the center dither at its native four-texel period.
    for (int offset = 0; offset < extraWidth; offset += 4)
        DrawTextureRec(vignette, {halfWidth, 0.f, static_cast<float>(std::min(4, extraWidth - offset)), height},
                       {halfWidth + offset, 0.f}, tint);
    DrawTextureRec(vignette, {halfWidth, 0.f, halfWidth, height}, {halfWidth + extraWidth, 0.f}, tint);
}

void ResetScreenOverlayState() {
    s_vignetteTime = 0.f;
    s_bossWarnPhase = 0.f;
}

void DrawScreenOverlays(const QPlayerHP& qPlayerHP, int overlayWidth) {
    if (gPlayerHitFlash.timer > 0.f) {
        float r = gPlayerHitFlash.duration > 0.f ? gPlayerHitFlash.timer / gPlayerHitFlash.duration : 0.f;
        if (r > 1.f)
            r = 1.f;
        const uint8_t a = static_cast<uint8_t>(r * 120.f);
        DrawVignette({214, 82, 88, a}, overlayWidth);
    }

    float playerHpRatio = 1.f;
    qPlayerHP.each([&](const HPComponent& hp) {
        if (hp.max > 0.f)
            playerHpRatio = hp.current / hp.max;
    });
    if (playerHpRatio < 0.3f && playerHpRatio >= 0.f) {
        s_vignetteTime = WorldVisualTime();
        const float pulse = 0.5f + 0.5f * std::sin(s_vignetteTime * 4.f);
        const uint8_t alpha = static_cast<uint8_t>(90.f * pulse * (1.f - playerHpRatio / 0.3f));
        DrawVignette({220, 146, 76, alpha}, overlayWidth);
    }

    if (gBossIncoming.active && gBossIncoming.timer > 0.f) {
        s_bossWarnPhase = WorldVisualTime();
        const float pulse = 0.5f + 0.5f * std::sin(s_bossWarnPhase * 9.f);
        const uint8_t alpha = static_cast<uint8_t>(100.f * pulse);
        DrawVignette({164, 112, 194, alpha}, overlayWidth);
    }

    // Boss Noise skill: drifting fog. Each cloud cross-fades between two baked puffs (shape churn),
    // wears its own hue from the cold range and breathes in opacity. The red, orange and violet
    // vignettes above stay reserved for hits, low hull and the boss warning.
    const ScreenNoiseController& fog = GetScreenNoise();
    if (fog.active()) {
        static Texture2D puffs[ScreenNoiseController::kPuffVariants]{};
        static const char* const kPuffIds[] = {"vfx_fog_puff_a", "vfx_fog_puff_b", "vfx_fog_puff_c", "vfx_fog_puff_d"};
        for (int i = 0; i < ScreenNoiseController::kPuffVariants; ++i)
            if (!puffs[i].id)
                puffs[i] = GetPixelVfx(kPuffIds[i]);
        // Three density bands per puff, outermost first (frames of the baked sheet): the rim wears the
        // cloud's hue, the middle and the core the opposite one, each band with its own opacity, so the
        // cloud reads as layers of fog rather than a flat stain.
        constexpr float kBandAlpha[3] = {0.36f, 0.68f, 1.0f};
        constexpr float kBandSat[3] = {0.65f, 0.6f, 0.35f};
        constexpr float kBandVal[3] = {0.55f, 0.85f, 1.0f};
        const float fogScaleX = static_cast<float>(overlayWidth) / DisplayCanvas::kPixelGridWidth;
        for (const FogCloud& c : fog.clouds()) {
            if (!c.alive || c.alpha <= 0.002f)
                continue;
            const float half = c.diameter * 0.5f;
            const Rectangle dst{std::round(c.x * fogScaleX - half), std::round(c.y - half), c.diameter, c.diameter};
            for (int band = 0; band < 3; ++band) {
                const Color rgb = ColorFromHSV(band == 0 ? c.hue : 460.f - c.hue, kBandSat[band], kBandVal[band]);
                for (int layer = 0; layer < 2; ++layer) {
                    const Texture2D tex = puffs[layer ? c.puffB : c.puffA];
                    const float share = layer ? c.mix : 1.f - c.mix;
                    const uint8_t a = static_cast<uint8_t>(std::clamp(c.alpha * kBandAlpha[band] * share, 0.f, 1.f) * 255.f);
                    if (tex.width < 480 || a == 0)
                        continue;
                    DrawTexturePro(tex, {band * 160.f, 0.f, 160.f, 160.f}, dst, {0.f, 0.f}, 0.f, {rgb.r, rgb.g, rgb.b, a});
                }
            }
        }
    }
}
