#include "systems/special_enemy_system.hpp"
#include "components/special_enemies.hpp"
#include "components/hazards.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/vfx.hpp"
#include "data/data_registry.hpp"
#include "render/visual_style.hpp"
#include "render/hull_overlay.hpp"
#include "render/render_helpers.hpp"
#include "render/camera_state.hpp"
#include "render/sprite_renderer.hpp"
#include <raylib.h>
#include <cmath>
#include <algorithm>
#include <vector>
#include <unordered_map>

namespace {
// The thrown bomb has its own sprite; its blast area is drawn by DrawHazardImpactFeedback.
void bomb(float x, float y) {
    DrawHullSprite(GetPresentationTexture(PresentationArt::EnemyBomb), {x, y}, 1.f, 0.f, WHITE);
}

// Fan wave: a faint trailing band behind a bright leading edge, fading as it
// spends its lifetime. One pink hue no other threat uses, and nothing fills the
// whole fan, so a few waves stay readable next to bullets and hazards.
void sonicWave(const SonicWave& w) {
    const float front = std::min(w.range(), w.speed * w.age);
    if (front < 2.f)
        return;
    const float fade =
        w.age < w.lifetime ? 1.f - .6f * (w.age / w.lifetime) : .4f * std::max(0.f, 1.f - (w.age - w.lifetime) / .3f);
    const float centre = std::atan2(w.dirY, w.dirX) * RAD2DEG, half = w.halfAngle * RAD2DEG;
    const float band = std::max(9.f * gDataRegistry.worldSizeScale(), gDataRegistry.getPlayer().visualSize * .55f);
    const Vector2 origin{w.x, w.y};
    DrawRing(origin, std::max(0.f, front - band), front, centre - half, centre + half, 28,
             Fade(Color{255, 90, 200, 255}, .20f * fade));
    visual::AreaTelegraph(origin, front, Fade(Color{255, 232, 250, 255}, .75f * fade), centre - half, centre + half);
}

struct PoisonPuff {
    Vector2 center, activeFrom, activeTo;
    float radius, angle, alpha, heat;
    bool active;
};

struct PoisonCloud {
    float x = 0.f, y = 0.f, age = 0.f, lifetime = 0.f, warning = 0.f, radius = 0.f;
    Vector2 activeFrom{}, activeTo{};
    int count = 0;
    bool active = false, hasActiveSegment = false;
};

static std::unordered_map<uint64_t, PoisonCloud> s_poisonClouds;
static std::vector<PoisonPuff> s_poisonPuffs;

void poisonField(const SpecialEnemyWorld& state) {
    if (state.trails.empty())
        return;
    const Texture2D texture = GetPoisonSmokeTexture();
    if (!texture.id)
        return; // Required texture is loaded before entering gameplay.
    s_poisonClouds.clear();
    const float spacing = std::max(2.f, gDataRegistry.getPlayer().visualSize * .82f);
    // Several short collision segments feed one plume. Rendering a hot core
    // for every segment made their additive layers saturate into a white tube.
    for (const auto& s : state.trails) {
        if (s.age >= s.lifetime || s.radius <= 0.f)
            continue;
        const float x = (s.x1 + s.x2) * .5f, y = (s.y1 + s.y2) * .5f;
        const int ix = static_cast<int>(std::floor(x / spacing)), iy = static_cast<int>(std::floor(y / spacing));
        const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(ix)) << 32) | static_cast<uint32_t>(iy);
        auto& cloud = s_poisonClouds[key];
        const bool active = s.age >= s.warning;
        if (cloud.count == 0 || (active && !cloud.active) || (active == cloud.active && s.age < cloud.age)) {
            cloud.age = s.age;
            cloud.lifetime = s.lifetime;
            cloud.warning = s.warning;
            cloud.active = active;
        }
        cloud.x += x;
        cloud.y += y;
        ++cloud.count;
        cloud.radius = std::max(cloud.radius, s.radius);
        if (active && !cloud.hasActiveSegment) {
            cloud.activeFrom = {s.x1, s.y1};
            cloud.activeTo = {s.x2, s.y2};
            cloud.hasActiveSegment = true;
        }
    }
    s_poisonPuffs.clear();
    s_poisonPuffs.reserve(s_poisonClouds.size());
    for (const auto& [key, s] : s_poisonClouds) {
        const float life = std::clamp(s.age / std::max(.01f, s.lifetime), 0.f, 1.f);
        const float fade = std::clamp(s.age / .12f, 0.f, 1.f) * std::clamp((s.lifetime - s.age) / .65f, 0.f, 1.f);
        uint64_t seed = key;
        seed ^= seed >> 30;
        seed *= 0xbf58476d1ce4e5b9ULL;
        seed ^= seed >> 27;
        const float phase = (seed % 1024) * 6.2831853f / 1024.f;
        const float turn = (seed & 1) ? 18.f : -14.f;
        const float size = s.radius * (1.20f + .30f * life);
        const Vector2 center{s.x / s.count + std::sin(phase + s.age * 2.7f) * s.radius * .22f,
                             s.y / s.count + std::cos(phase + s.age * 2.1f) * s.radius * .22f};
        if (gCameraState.initialized) {
            const float z = std::max(.01f, gCameraState.camera.zoom);
            if (std::abs(center.x - gCameraState.camera.target.x) > gCameraState.baseWidth * .5f / z + size ||
                std::abs(center.y - gCameraState.camera.target.y) > gCameraState.baseHeight * .5f / z + size)
                continue;
        }
        const bool active = s.active;
        const float heat = active ? std::clamp((s.age - s.warning) / .14f, 0.f, 1.f) * (1 - life * .55f) *
                                        (.65f + .35f * std::sin(s.age * 6.f + phase))
                                  : 0.f;
        s_poisonPuffs.push_back({center, s.activeFrom, s.activeTo, size, phase * RAD2DEG + s.age * turn,
                                fade * (active ? .72f : .20f), heat, active});
    }
    if (s_poisonPuffs.empty())
        return;
    // Smoke is a native-size puff sprite; wide clouds get a few more puffs around the centre.
    for (const auto& p : s_poisonPuffs) {
        const float units = SpriteUnitsPerTexel();
        const int puffs = p.radius > 36.f * units ? 3 : 1;
        for (int i = 0; i < puffs; ++i) {
            const float a = p.angle * DEG2RAD + i * 2.094f;
            const Vector2 c{p.center.x + (puffs > 1 ? std::cos(a) * p.radius * .45f : 0.f),
                            p.center.y + (puffs > 1 ? std::sin(a) * p.radius * .45f : 0.f)};
            DrawHullSprite(texture, c, 1.f, 0.f, Fade(WHITE, std::clamp(p.alpha * 1.3f, 0.f, 1.f)),
                           // Through int64_t: a negative float cast straight to an unsigned type is undefined.
                           static_cast<uint64_t>(static_cast<int64_t>(p.center.x * 31 + p.center.y * 17)) + i);
        }
    }
}

} // namespace

void ResetSpecialEnemyRenderState() {
    s_poisonClouds.clear();
    s_poisonPuffs.clear();
}

void DrawSpecialEnemyHazards(flecs::world& world) {
    const auto* state = world.try_get<SpecialEnemyWorld>();
    if (!state)
        return;
    poisonField(*state);
    for (const auto& b : state->bombs) {
        if (b.exploded)
            visual::Blast({b.x, b.y}, b.radius, 1 - b.effectRemaining / kMineBlastSeconds, {255, 117, 48, 255});
        else
            bomb(b.x, b.y);
    }
    for (const auto& w : state->waves)
        sonicWave(w);
}
