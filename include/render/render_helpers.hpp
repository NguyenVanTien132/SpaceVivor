#pragma once

#include "components/bullet_effects.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/transform.hpp"
#include "components/vfx.hpp"

#include "flecs.h"
#include "raylib.h"

using QSprite = flecs::query<const TransformComponent, const RenderComponent, SpriteComponent>;
using QCircle = flecs::query<const TransformComponent, const RenderComponent>;
using QWeaponEnt = flecs::query<const TransformComponent, const RenderComponent, const WeaponPickupData>;
using QPlayerHP = flecs::query<const HPComponent>;
using QHUDPlayer = flecs::query<const TransformComponent, const HPComponent, const DashState>;
using QDecoyZ = flecs::query<const TransformComponent, const DecoyData>;
using QExplZ = flecs::query<const TransformComponent, const ExplosionFx>;
using QDamageText = flecs::query<const TransformComponent, const DamageTextData>;
// Off-screen indicator source queries (health pickups, magnet boosts, boss).
// Health/magnet carry RenderComponent so the pickup glow pass can reuse them.
using QHealthEnt = flecs::query<const TransformComponent, const RenderComponent>;
using QMagnetEnt = flecs::query<const TransformComponent, const RenderComponent>;
using QPositionOnly = flecs::query<const TransformComponent>;

void DrawWorldEntities(const QSprite& qSprite, const QCircle& qCircle, float cx, float cy, float hw, float hh);
// All world animation uses scaled simulation time; menu/UI animation is separate.
void BeginWorldVisualFrame(float simulationDt);
float WorldVisualTime();
void ResetWorldEntityRenderState();
// World-space weapon pickup icons (boss drops). Falls back to a colored circle
// per RenderComponent when the icon art is missing.
void DrawWeaponPickups(const QWeaponEnt& qWeaponEnt, float cx, float cy, float hw, float hh);
// Pulsing glow halos under weapon/health/magnet pickups. Draw before the
// entity pass so the halo sits beneath the sprite/icon.
void DrawPickupGlows(const QWeaponEnt& qWeaponEnt, const QHealthEnt& qHealth, const QMagnetEnt& qMagnet, float cx,
                     float cy, float hw, float hh);
void DrawDamageTexts(const QDamageText& qDamageText);
void DrawEffectFields(const QDecoyZ& qDecoy, const QExplZ& qExpl);
void DrawScreenOverlays(const QPlayerHP& qPlayerHP, int overlayWidth);
struct PriorityIndicatorQueries {
    QWeaponEnt weapons;
    QHealthEnt health;
    QMagnetEnt magnets;
    QPositionOnly bosses;
    QPositionOnly collectors;
    QDecoyZ decoys;
};

void DrawWeaponIndicators(const QWeaponEnt& qWeaponEnt, const Camera2D& cam, int bw, int bh);
PriorityIndicatorQueries BuildPriorityIndicatorQueries(flecs::world& world);
void DrawPriorityIndicators(const PriorityIndicatorQueries& queries);
void DrawTargetIndicators(const QHealthEnt& qHealth, const QMagnetEnt& qMagnet, const QPositionOnly& qBoss,
                          const QPositionOnly& qCollector, const Camera2D& cam, int bw, int bh);
void DrawPlayerWorldHud(const QHUDPlayer& qHUDPlayer);
void PresentRenderTarget(int bw, int bh);
// Quarter-resolution, separable backdrop blur shared by in-game glass panels.

// Reset per-run overlay/HUD timers. Call from ResetGameForNewRun().
void ResetScreenOverlayState();
void ResetPlayerWorldHudState();
void ResetSpecialEnemyRenderState();
