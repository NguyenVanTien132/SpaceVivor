#include "data/data_registry.hpp"
#include "systems/hazard_system.hpp"
#include "systems/special_enemy_system.hpp"
#include "render/sprite_renderer.hpp"
#include "render/visual_style.hpp"
#include "render/render_helpers.hpp"
#include "components/hazards.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"
#include "components/special_enemies.hpp"
#include "components/transform.hpp"
#include <raylib.h>
#include <algorithm>
#include <cmath>
namespace {
float clamp01(float value) {
    return std::clamp(value, 0.f, 1.f);
}
} // namespace

HazardRenderQueries BuildHazardRenderQueries(flecs::world& world) {
    return {
        world.query_builder<const TransformComponent, const HitboxComponent, const AsteroidHazard>()
            .with<ActiveTag>()
            .build(),
        world.query_builder<const TransformComponent, const MineHazard>().with<ActiveTag>().build(),
        world.query_builder<const TransformComponent, const BlackHoleHazard>().with<ActiveTag>().build(),
        world.query_builder<const TransformComponent, const SpecialEnemyState>()
            .with<EnemyTag>()
            .with<ActiveTag>()
            .build()
    };
}

void DrawHazards(flecs::world& world, const HazardRenderQueries& queries) {
    DrawSpecialEnemyHazards(world);
    queries.asteroids.each([](flecs::entity entity, const TransformComponent& pos, const HitboxComponent& hitbox,
                 const AsteroidHazard& asteroid) {
            const float r = std::max(12.f, hitbox.radius);
            const auto rockType = SpriteType::Asteroid;
            // Six looks per size class (3 materials x 2 shapes); the sprite is as big as the rock's hit circle,
            // so the class is the one whose picture is closest to it (one texel = two world units).
            const auto look = ResolveStableSpriteVariant(static_cast<uint64_t>(entity.id()), rockType, 6u);
            const uint32_t sizeClass = r < 21.f ? 0u : r < 32.f ? 1u : 2u;
            const uint32_t rockVariant = sizeClass * 6u + look;
            auto texture = GetSpriteVariantTexture(rockType, rockVariant);
            if (!texture.id)
                texture = gSpriteTextures[static_cast<int>(rockType)];
            if (asteroid.breakRemaining > 0.f) {
                // The material (iron, rust, ice) picks the break sheet: grey, rust, ice.
                static const char* const kBreak[] = {"vfx_asteroid_break_grey", "vfx_asteroid_break_rust",
                                                     "vfx_asteroid_break_ice"};
                const Texture2D shatter = GetPixelVfx(kBreak[look / 2]);
                DrawSpriteProgress(shatter, {pos.x, pos.y}, 1 - clamp01(asteroid.breakRemaining / kAsteroidBreakSeconds));
                return;
            }
            const float rotation = WorldVisualTime() * 2.2f + static_cast<float>(entity.id() % 73u) * 4.9f;
            if (texture.id)
                DrawHullSprite(texture, {pos.x, pos.y}, r, rotation, WHITE, entity.id());
        });

    queries.mines.each(
        [](flecs::entity, const TransformComponent& pos, const MineHazard& mine) {
            const Vector2 center{pos.x, pos.y};
            if (mine.detonated) {
                const float progress = 1 - clamp01(mine.effectRemaining / kMineBlastSeconds);
                visual::Blast(center, mine.blastRadius, progress, Color{255, 98, 68, 255});
                return;
            }
            // The mine idles with its own blink; once triggered the fast warning clip plays.
            const Texture2D sprite = GetPresentationTexture(PresentationArt::ProximityMine);
            const bool warning = mine.triggered;
            DrawHullSprite(sprite, center, 1.f, 0.f, WHITE, 0, GetSpriteClip(sprite, warning ? "warn" : "idle"));
        });

    queries.blackHoles.each(
        [](flecs::entity, const TransformComponent& pos, const BlackHoleHazard& hole) {
            const Vector2 center{pos.x, pos.y};
            // The player's own hole reads as friendly: cyan instead of hazard violet.
            const bool friendly = hole.owner == HazardOwner::Player;
            const Texture2D sprite =
                GetPresentationTexture(!friendly ? PresentationArt::BlackHole
                                   : hole.ultimate ? PresentationArt::BlackHoleUltimate
                                                   : PresentationArt::BlackHoleFriendly);
            if (hole.phase == BlackHolePhase::Exploded) {
                DrawSpriteProgress(sprite, center, 1 - clamp01(hole.explosionRemaining / kBlackHoleBlastSeconds),
                                   GetSpriteClip(sprite, "blast"));
                return;
            }
            const Color aura = friendly ? Color{97, 232, 242, 255} : Color{194, 146, 248, 255};
            const float pull = GetBlackHolePullRadius(hole);
            const float growth = hole.growthSeconds > 0.f ? clamp01(hole.ageSeconds / hole.growthSeconds) : 1.f;
            // The pull radius stays a code-drawn ring; the hole itself is the sprite sheet.
            visual::AreaTelegraph(center, pull, Fade(aura, .28f));
            if (hole.phase == BlackHolePhase::Warning) {
                // Progress of the warning, so the collapse always plays out whole whatever its length.
                const float warned = 1.f - clamp01(hole.warningRemaining / std::max(.01f, hole.warningSeconds));
                DrawSpriteProgress(sprite, center, warned, GetSpriteClip(sprite, "warn"));
            } else if (growth < 1.f && friendly) {
                DrawSpriteProgress(sprite, center, growth, GetSpriteClip(sprite, "grow"));
            } else if (growth < 1.f) {
                // The environment hole grows for seconds: a short opening, then the steady swirl at growing sizes.
                constexpr float kOpenSeconds = .75f;
                if (hole.ageSeconds < kOpenSeconds) {
                    DrawSpriteProgress(sprite, center, hole.ageSeconds / kOpenSeconds, GetSpriteClip(sprite, "open"));
                } else {
                    static const char* const kTier[] = {"t0", "t1", "t2", "t3"};
                    const int tier = std::min(3, static_cast<int>(growth * 5.f));
                    DrawHullSprite(sprite, center, 1.f, 0.f, WHITE, 0, GetSpriteClip(sprite, growth < .8f ? kTier[tier] : "loop"));
                }
            } else {
                DrawHullSprite(sprite, center, 1.f, 0.f, WHITE, 0, GetSpriteClip(sprite, "loop"));
            }
        });
}

void DrawHazardImpactFeedback(flecs::world& world, const HazardRenderQueries& queries) {
    // Pending-damage areas, drawn after actor hulls so no hull can hide the real edge.
    const auto pulse = [](float t) {
        return .72f + .18f * std::sin(WorldVisualTime() * (t > .7f ? 10.f : 6.f));
    };
    if (const auto* special = world.try_get<SpecialEnemyWorld>()) {
        for (const auto& bomb : special->bombs)
            if (!bomb.exploded) {
                const float t = 1.f - clamp01(bomb.remaining / std::max(.01f, bomb.fuse));
                visual::AreaTelegraph({bomb.x, bomb.y}, bomb.radius, Fade(Color{255, 188, 112, 235}, pulse(t)));
            }
    }
    queries.specialEnemies.each([&](const TransformComponent& pos, const SpecialEnemyState& state) {
            if (!state.armed)
                return;
            const float t = 1.f - clamp01(state.timer / std::max(.01f, state.tuning.windup));
            const float radius = state.tuning.blastRadius * gDataRegistry.getPlayer().visualSize * 2.f;
            visual::AreaTelegraph({pos.x, pos.y}, radius, Fade(Color{255, 188, 112, 235}, pulse(t)));
        });
    queries.mines.each(
        [](const TransformComponent& pos, const MineHazard& mine) {
            if (!mine.triggered || mine.detonated)
                return;
            const float phase = mine.warningRemaining * 4.6f;
            const float alpha = .68f + .20f * std::sin(WorldVisualTime() * 9.f + phase);
            visual::AreaTelegraph({pos.x, pos.y}, mine.blastRadius, Fade(Color{255, 91, 72, 250}, alpha));
        });
    queries.blackHoles.each(
        [](const TransformComponent& pos, const BlackHoleHazard& hole) {
            if (hole.phase != BlackHolePhase::Warning)
                return;
            const float alpha = .78f + .22f * std::sin(WorldVisualTime() * 10.f);
            visual::AreaTelegraph(
                {pos.x, pos.y}, hole.blastRadius,
                Fade(hole.owner == HazardOwner::Player ? Color{97, 232, 242, 235} : Color{255, 132, 83, 235}, alpha));
        });
}
