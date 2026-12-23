#include "render/render_helpers.hpp"

#include "data/data_registry.hpp"
#include "render/camera_state.hpp"
#include "render/ui_textures.hpp"
#include "render/sprite_renderer.hpp"
#include "components/bullet_effects.hpp"
#include "components/collector.hpp"
#include "components/tags.hpp"
#include "ui/game_state.hpp"
#include "systems/upgrade_bonuses.hpp"

#include <algorithm>
#include <cmath>
#include <vector>
#include <raylib.h>

static std::vector<Vector2> s_indicatorPositions;

void ResetPlayerWorldHudState() {
    s_indicatorPositions.clear();
}

namespace {
// HUD space is texels (1 unit = 1 texel), so a sheet frame or static icon is drawn at its own pixel size.
void DrawHudSprite(Texture2D texture, Vector2 center, float degrees) {
    if (!texture.id)
        return;
    SpriteQuad q{{0.f, 0.f, static_cast<float>(texture.width), static_cast<float>(texture.height)},
                 static_cast<float>(texture.width), static_cast<float>(texture.height)};
    if (GetSpriteAnim(texture)) {
        q = ResolveSpriteQuad(texture, 1.f);
        q.width /= SpriteUnitsPerTexel();
        q.height /= SpriteUnitsPerTexel();
    }
    DrawTexturePro(texture, q.src, {center.x, center.y, q.width, q.height}, {q.width * .5f, q.height * .5f}, degrees,
                   WHITE);
}
// Round item badge on the viewport edge with an arrow toward an off-screen target; nothing is drawn while the target
// is on screen. Nearby badges slide along the edge to stay distinguishable. The ring pulses so it stands out.
void DrawEdgeIndicator(float worldX, float worldY, const Camera2D& cam, float bwf, float bhf, Texture2D itemIcon,
                       Color color, const char* arrowId, bool collector = false) {
    const Vector2 sp = GetWorldToScreen2D({worldX, worldY}, cam);
    const bool inside = sp.x >= 0 && sp.x <= bwf && sp.y >= 0 && sp.y <= bhf;
    const Vector2 center{bwf * .5f, bhf * .5f};
    const float sx = sp.x - center.x;
    const float sy = sp.y - center.y;
    const float distSq = sx * sx + sy * sy;
    if (inside || distSq < .01f)
        return;
    constexpr float kEdgeMargin = 44.f; // badge radius + arrow reach + arrow half-size, so the arrow stays on screen
    const float halfW = center.x - kEdgeMargin, halfH = center.y - kEdgeMargin;
    const float distance = std::sqrt(distSq);
    const Vector2 dir{sx / distance, sy / distance};
    const float tx = std::abs(dir.x) > .0001f ? halfW / std::abs(dir.x) : 1e9f;
    const float ty = std::abs(dir.y) > .0001f ? halfH / std::abs(dir.y) : 1e9f;
    const bool verticalEdge = tx < ty;
    Vector2 p{center.x + dir.x * std::min(tx, ty), center.y + dir.y * std::min(tx, ty)};
    const Vector2 initial = p;
    constexpr float kMinOverlapDistSq = 34.f * 34.f;
    for (int attempt = 0; attempt < 18; ++attempt) {
        bool overlap = false;
        for (auto other : s_indicatorPositions) {
            const float dx = p.x - other.x;
            const float dy = p.y - other.y;
            if (dx * dx + dy * dy < kMinOverlapDistSq) {
                overlap = true;
                break;
            }
        }
        if (!overlap)
            break;
        const float offset = ((attempt / 2) + 1) * 35.f * ((attempt % 2) != 0 ? 1.f : -1.f);
        p = initial;
        if (verticalEdge)
            p.y = std::clamp(p.y + offset, kEdgeMargin, bhf - kEdgeMargin);
        else
            p.x = std::clamp(p.x + offset, kEdgeMargin, bwf - kEdgeMargin);
    }
    s_indicatorPositions.push_back(p);
    if (collector)
        itemIcon = gSpriteTextures[static_cast<int>(SpriteType::Collector)];
    const float pulse = .5f + .5f * std::sin(static_cast<float>(GetTime()) * 7.f);
    const Vector2 c{std::round(p.x), std::round(p.y)};
    DrawCircleV({c.x + 2, c.y + 2}, 17.f, {0, 0, 0, 150});
    DrawCircleV(c, 17.f, {5, 15, 25, 245});
    DrawRing(c, 15.f, 17.f, 0.f, 360.f, 40, Fade(color, .7f + .3f * pulse));
    DrawRing(c, 18.f, 19.f, 0.f, 360.f, 40, Fade(color, .2f + .4f * pulse));
    DrawHudSprite(itemIcon, {std::round(p.x), std::round(p.y)}, 0.f);
    const float angle = std::atan2(dir.y, dir.x) * RAD2DEG + 90.f;
    const float reach = 26.f + pulse * 2.f;
    DrawHudSprite(GetPixelVfx(arrowId), {std::round(p.x + dir.x * reach), std::round(p.y + dir.y * reach)}, angle);
}
} // namespace

PriorityIndicatorQueries BuildPriorityIndicatorQueries(flecs::world& world) {
    return {
        world.query_builder<const TransformComponent, const RenderComponent, const WeaponPickupData>()
            .with<WeaponEntityTag>()
            .with<ActiveTag>()
            .build(),
        world.query_builder<const TransformComponent, const RenderComponent>()
            .with<HealthPickupTag>()
            .with<ActiveTag>()
            .build(),
        world.query_builder<const TransformComponent, const RenderComponent>()
            .with<MagnetBoostTag>()
            .with<ActiveTag>()
            .build(),
        world.query_builder<const TransformComponent>().with<BossTag>().with<ActiveTag>().build(),
        world.query_builder<const TransformComponent>().with<CollectorState>().with<ActiveTag>().build(),
        world.query_builder<const TransformComponent, const DecoyData>()
            .with<DecoyEntityTag>()
            .with<ActiveTag>()
            .build()
    };
}

void DrawPriorityIndicators(const PriorityIndicatorQueries& queries) {
    if (!gCameraState.initialized || gGameState.getState() != GameState::InGame)
        return;
    const Rectangle viewport = CameraRenderViewport(gCameraState, GetScreenWidth(), GetScreenHeight());
    if (viewport.width <= 0.f || viewport.height <= 0.f)
        return;
    Camera2D overlay{};
    overlay.zoom = viewport.width / gCameraState.baseWidth;
    overlay.offset = {viewport.x, viewport.y};
    BeginMode2D(overlay);
    DrawWeaponIndicators(queries.weapons, gCameraState.camera, gCameraState.baseWidth, gCameraState.baseHeight);
    DrawTargetIndicators(queries.health, queries.magnets, queries.bosses, queries.collectors, gCameraState.camera,
                         gCameraState.baseWidth, gCameraState.baseHeight);
    EndMode2D();
}

void DrawWeaponIndicators(const QWeaponEnt& qWeaponEnt, const Camera2D& cam, int bw, int bh) {
    const float bwf = static_cast<float>(bw);
    const float bhf = static_cast<float>(bh);
    s_indicatorPositions.clear();
    qWeaponEnt.each([&](const TransformComponent& wt, const RenderComponent&, const WeaponPickupData& wpd) {
        Texture2D weaponItemIcon = GetWeaponIcon(wpd.defId);
        DrawEdgeIndicator(wt.x, wt.y, cam, bwf, bhf, weaponItemIcon, Color{255, 190, 84, 255}, "vfx_edge_arrow_gold");
    });
}

void DrawTargetIndicators(const QHealthEnt& qHealth, const QMagnetEnt& qMagnet, const QPositionOnly& qBoss,
                          const QPositionOnly& qCollector, const Camera2D& cam, int bw, int bh) {
    const float bwf = static_cast<float>(bw);
    const float bhf = static_cast<float>(bh);

    const Texture2D healthItemIcon = gSpriteTextures[static_cast<int>(SpriteType::HealthPickup)];
    qHealth.each([&](const TransformComponent& t, const RenderComponent&) {
        DrawEdgeIndicator(t.x, t.y, cam, bwf, bhf, healthItemIcon, Color{116, 239, 194, 255}, "vfx_edge_arrow_heal");
    });

    const Texture2D magnetItemIcon = gSpriteTextures[static_cast<int>(SpriteType::Magnet)];
    qMagnet.each([&](const TransformComponent& t, const RenderComponent&) {
        DrawEdgeIndicator(t.x, t.y, cam, bwf, bhf, magnetItemIcon, Color{182, 149, 255, 255}, "vfx_edge_arrow_ion");
    });

    // A dedicated badge: reusing the boss sprite would draw the whole (huge) hull inside the plate.
    const Texture2D bossItemIcon = GetPixelVfx("vfx_icon_boss");
    qBoss.each([&](const TransformComponent& t) {
        DrawEdgeIndicator(t.x, t.y, cam, bwf, bhf, bossItemIcon, Color{255, 130, 123, 255}, "vfx_edge_arrow_boss");
    });
    qCollector.each([&](const TransformComponent& t) {
        DrawEdgeIndicator(t.x, t.y, cam, bwf, bhf, {}, Color{255, 208, 75, 255}, "vfx_edge_arrow_collector", true);
    });
}

void DrawPlayerWorldHud(const QHUDPlayer& qHUDPlayer) {
    Camera2D steady = gCameraState.camera;
    steady.offset = {gCameraState.baseWidth * .5f, gCameraState.baseHeight * .5f};
    qHUDPlayer.each([&](const TransformComponent& pt, const HPComponent& hp, const DashState& dash) {
        if (hp.current <= 0 || hp.max <= 0)
            return;
        const Vector2 w = GetWorldToScreen2D({pt.x, pt.y}, steady);
        const float x = std::round(w.x) - 14.f, y = std::round(w.y);
        if (hp.current < hp.max) {
            DrawRectangleRec({x, y - 28, 28, 3}, {7, 16, 26, 255});
            DrawRectangleRec({x, y - 28, std::round(28 * std::clamp(hp.current / hp.max, 0.f, 1.f)), 3},
                             hp.current / hp.max < .3f ? Color{248, 110, 94, 255} : Color{65, 219, 173, 255});
        }
        if (dash.cooldownTimer > 0 && !dash.disabled) {
            const float cooldown = std::max(.01f, dash.dashCooldown * gUpgradeBonuses.dashCDRMult);
            DrawRectangleRec({x, y - 24, 28, 2}, {7, 16, 26, 255});
            DrawRectangleRec({x, y - 24, std::round(28 * std::clamp(1 - dash.cooldownTimer / cooldown, 0.f, 1.f)), 2},
                             {89, 163, 221, 255});
        }
    });
}
