#include "render/render_helpers.hpp"
#include "render/visual_style.hpp"
#include "render/sprite_renderer.hpp"
#include "components/player_ship.hpp"
#include "components/combat.hpp"
#include "data/weapon_data.hpp"

#include <raylib.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>

void DrawEffectFields(const QDecoyZ& qDecoy, const QExplZ& qExpl) {
    qDecoy.each([](flecs::entity e, const TransformComponent& t, const DecoyData&) {
        Texture2D beacon = GetPresentationTexture(PresentationArt::DecoyBeacon);
        if (const auto* bullet = e.try_get<BulletComponent>()) {
            const int id = bullet->weaponId;
            const bool ultimate = IsUltimateWeaponId(id);
            const int family = ultimate ? id - kUltimateIdOffset : id;
            if (family == 6) {
                const Texture2D authored = GetWeaponProjectilePresentation(family, ultimate);
                if (authored.id)
                    beacon = authored;
            }
        }
        // The lure is a hologram of a fighter (nose up): turn it to its heading. Once it stops it keeps the last heading.
        static std::unordered_map<uint64_t, float> heading;
        float degrees = 0.f;
        if (const auto* v = e.try_get<VelocityComponent>(); v && std::hypot(v->vx, v->vy) > 1.f) {
            degrees = std::atan2(v->vy, v->vx) * RAD2DEG + 90.f;
            if (heading.size() > 256)
                heading.clear();
            heading[e.id()] = degrees;
        } else if (const auto found = heading.find(e.id()); found != heading.end()) {
            degrees = found->second;
        }
        DrawHullSprite(beacon, {t.x, t.y}, 13, degrees, WHITE);
    });

    qExpl.each([](flecs::entity, const TransformComponent& t, const ExplosionFx& fx) {
        const float progress = fx.life > 0 ? std::clamp(fx.age / fx.life, 0.f, 1.f) : 1.f;
        visual::Blast({t.x, t.y}, fx.maxRadius, progress, {fx.r, fx.g, fx.b, 255});
    });
}
