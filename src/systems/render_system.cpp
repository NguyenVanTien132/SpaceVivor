#include "systems/render_system.hpp"

#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/rendering.hpp"
#include "components/hazards.hpp"
#include "components/collector.hpp"
#include "core/ecs_world.hpp"
#include "render/camera_state.hpp"
#include "render/display_canvas.hpp"
#include "render/render_helpers.hpp"
#include "render/background_renderer.hpp"
#include "systems/hazard_system.hpp"

#include <cmath>
#include <rlgl.h>

void RegisterRenderSystem(flecs::world& world) {
    QSprite qSprite = world.query_builder<const TransformComponent, const RenderComponent, SpriteComponent>()
                          .with<ActiveTag>()
                          .without<HazardTag>()
                          .build();

    QCircle qCircle = world.query_builder<const TransformComponent, const RenderComponent>()
                          .with<ActiveTag>()
                          .without<SpriteComponent>()
                          .without<WeaponEntityTag>() // weapon pickups draw as icons in DrawWeaponPickups
                          .without<HazardTag>()
                          .build();

    QWeaponEnt qWeaponEnt =
        world.query_builder<const TransformComponent, const RenderComponent, const WeaponPickupData>()
            .with<WeaponEntityTag>()
            .with<ActiveTag>()
            .build();

    QPlayerHP qPlayerHP = world.query_builder<const HPComponent>().with<PlayerTag>().with<ActiveTag>().build();

    QHUDPlayer qHUDPlayer = world.query_builder<const TransformComponent, const HPComponent, const DashState>()
                                .with<PlayerTag>()
                                .with<ActiveTag>()
                                .build();

    QDecoyZ qDecoy = world.query_builder<const TransformComponent, const DecoyData>()
                         .with<DecoyEntityTag>()
                         .with<ActiveTag>()
                         .build();

    QExplZ qExpl = world.query_builder<const TransformComponent, const ExplosionFx>()
                       .with<ExplosionFxTag>()
                       .with<ActiveTag>()
                       .build();

    QDamageText qDamageText = world.query_builder<const TransformComponent, const DamageTextData>()
                                  .with<DamageTextTag>()
                                  .with<ActiveTag>()
                                  .build();

    QHealthEnt qHealth = world.query_builder<const TransformComponent, const RenderComponent>()
                             .with<HealthPickupTag>()
                             .with<ActiveTag>()
                             .build();

    QMagnetEnt qMagnet = world.query_builder<const TransformComponent, const RenderComponent>()
                             .with<MagnetBoostTag>()
                             .with<ActiveTag>()
                             .build();

    HazardRenderQueries hazardQueries = BuildHazardRenderQueries(world);

    world.system("RenderSystem")
        .kind(PhaseRender)
        .run([qSprite, qCircle, qWeaponEnt, qPlayerHP, qHUDPlayer, qDecoy, qExpl, qDamageText, qHealth,
              qMagnet, hazardQueries](flecs::iter& it) {
            auto& state = gCameraState;
            if (!state.initialized)
                return;

            const int bw = state.baseWidth;
            const int bh = state.baseHeight;
            const bool extendWidth = bw > state.configuredWidth;
            const float hz = state.camera.zoom;
            const float hw = (bw * 0.5f) / hz;
            const float hh = (bh * 0.5f) / hz;
            const float cx = state.camera.target.x;
            const float cy = state.camera.target.y;

            BeginTextureMode(state.renderTarget);
            ClearBackground({4, 5, 11, 255});
            DrawBackdrop({0.f, 0.f, static_cast<float>(bw), static_cast<float>(bh)}, cx, cy,
                         static_cast<float>(GetTime()), extendWidth);
            // Snap to whole texels for drawing only; the follow smoothing keeps its float target.
            Camera2D drawCamera = state.camera;
            drawCamera.target.x = std::round(drawCamera.target.x * hz) / hz;
            drawCamera.target.y = std::round(drawCamera.target.y * hz) / hz;
            BeginMode2D(drawCamera);
            BeginWorldVisualFrame(it.delta_time());
            flecs::world hazardWorld = it.world();
            DrawHazards(hazardWorld, hazardQueries);
            DrawPickupGlows(qWeaponEnt, qHealth, qMagnet, cx, cy, hw, hh);
            DrawWorldEntities(qSprite, qCircle, cx, cy, hw, hh);
            DrawHazardImpactFeedback(hazardWorld, hazardQueries);
            DrawWeaponPickups(qWeaponEnt, cx, cy, hw, hh);
            DrawEffectFields(qDecoy, qExpl);
            DrawDamageTexts(qDamageText);
            EndMode2D();
            EndTextureMode();

            // HUD layer: transparent target, true alpha accumulation (alpha channel blends too).
            BeginTextureMode(state.hudTarget);
            ClearBackground(BLANK);
            rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA,
                                      RL_FUNC_ADD, RL_FUNC_ADD);
            BeginBlendMode(BLEND_CUSTOM_SEPARATE);
            DrawScreenOverlays(qPlayerHP, extendWidth ? bw : DisplayCanvas::kPixelGridWidth);
            DrawPlayerWorldHud(qHUDPlayer);
            EndBlendMode();
            EndTextureMode();

            PresentRenderTarget(bw, bh);
        });
}
