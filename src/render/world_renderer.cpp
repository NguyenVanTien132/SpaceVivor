#include "render/render_helpers.hpp"
#include "render/engine_trail.hpp"
#include "systems/ability_effects.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/devtool_state.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/special_enemy_system.hpp"
#include "systems/vfx_cue.hpp"
#include "render/sprite_renderer.hpp"
#include "render/ui_textures.hpp"
#include "render/visual_style.hpp"
#include "render/hull_overlay.hpp"
#include "data/data_registry.hpp"
#include "core/game_runtime.hpp"
#include "components/player_ship.hpp"
#include "components/boss_abilities.hpp"
#include "components/combat.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "components/collector.hpp"
#include "components/special_enemies.hpp"
#include <algorithm>
#include <cmath>
#include <array>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

bool IsShip(uint8_t t) {
    return t <= static_cast<uint8_t>(SpriteType::Boss);
}
bool IsBullet(uint8_t t) {
    return t == static_cast<uint8_t>(SpriteType::Bullet) ||
           (t >= static_cast<uint8_t>(SpriteType::Bullet0) && t <= static_cast<uint8_t>(SpriteType::BulletEnemy));
}
// Art for an enemy bullet variant (see kBulletVariant* in boss_ability_system.hpp); 0 and unknown ids use the Gamma shot.
Texture2D enemyBulletTexture(uint8_t variant, Texture2D gammaShot) {
    switch (variant) {
    case 1:
        return GetPresentationTexture(PresentationArt::EnemyBulletMagenta);
    case 2:
        return GetPresentationTexture(PresentationArt::EnemyBulletViolet);
    case 3:
        return GetPresentationTexture(PresentationArt::EnemyBulletSlow);
    case 4:
        return GetPresentationTexture(PresentationArt::EnemyBulletSplit);
    case 5:
        return GetPresentationTexture(PresentationArt::EnemyBulletAccel);
    case 6:
        return GetPresentationTexture(PresentationArt::EnemyBulletChild);
    default:
        return gammaShot;
    }
}
// Embers left in space (engine_trail.hpp): each is a plume frame that stays where it was dropped, drifts and fades.
constexpr TrailStyle kPlayerDashTrail{.03f, .60f, .72f, .33f, 240, true};
constexpr float kPlayerDashPlumeScale = 1.1f;
constexpr TrailStyle kPlayerCruiseTrail{.09f, .30f, .35f, .15f, 130, false};
constexpr float kPlayerCruisePlumeScale0 = .45f, kPlayerCruisePlumeScale1 = .60f, kPlayerCruisePlumeAlpha = 170.f;
constexpr float kPlayerCruiseThreshold = .15f; // fraction of PlayerStats::speed
constexpr TrailStyle kEnemySurgeTrail{.04f, .45f, .55f, .25f, 210, false};
constexpr float kEnemySurgePlumeScale = .8f, kEnemySurgePlumeAlpha = 230.f;
constexpr TrailStyle kBossChargeTrail{.03f, .55f, .90f, .40f, 230, false};
constexpr float kBossChargePlumeScale = 1.2f, kBossChargePlumeScalePerTier = .15f, kBossChargePlumeAlpha = 255.f;

// The dev-tool can switch every engine trail off to measure its cost.
bool EngineTrailsOn() {
#ifdef SPACEVIVOR_DEVTOOL
    return !gDevToolEngineTrailOff;
#else
    return true;
#endif
}

// Enemies only trail while they burst forward: a Hollow or Dash-mutation dash, a boss charge or a bomber lunge.
// A time-frozen enemy is skipped so its embers do not pile up on one spot.
bool IsEnemySurging(flecs::entity e) {
    if (!EngineTrailsOn() || (!e.has<EnemyTag>() && !e.has<BossTag>()))
        return false;
    if (IsFrozenFor(e))
        return false;
    if (IsEnemyDashing(e))
        return true;
    const auto* special = e.try_get<SpecialEnemyState>();
    return special && special->lunging;
}

struct EnemyTrailCmd {
    SpriteType type;
    uint32_t variant;
    uint64_t id;
    Vector2 center;
    float angle;
    uint8_t alpha;
    uint32_t tier;
    bool boss;
};

float Hash01(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return static_cast<float>(v & 0xffffu) / 65535.f;
}

// Scaled simulation time, and its value at the previous world frame (the ember emit window).
double s_visualClock = 0, s_prevVisualClock = 0;

uint32_t SocketPhaseSeed(uint64_t entityId, int socket) {
    return static_cast<uint32_t>(entityId ^ (entityId >> 32)) * 2654435761u + static_cast<uint32_t>(socket) * 40503u;
}

// look: the hull's row in the trail atlas (GetTrailAtlasRow).
void DropTrailPuff(uint8_t look, uint32_t phaseSeed, Vector2 at, float angleDeg, const TrailStyle& style) {
    const float now = static_cast<float>(s_visualClock);
    if (!TrailEmitDue(static_cast<float>(s_prevVisualClock), now, style.interval, phaseSeed))
        return;
    static uint32_t counter = 0;
    const uint32_t seed = ++counter * 2654435761u;
    AddTrailPuff({at.x, at.y, angleDeg + (Hash01(seed) - .5f) * 40.f, now, style.life, style.scale0, style.scale1, seed,
                  look, style.alpha0, style.over});
}

// over: the pass drawn on top of the world sprites (player dash) rather than under them.
void DrawTrailPuffs(bool over) {
    const Texture2D atlas = GetTrailAtlas();
    if (!atlas.id || !EngineTrailsOn())
        return;
    const float now = static_cast<float>(s_visualClock), units = SpriteUnitsPerTexel();
    const TrailPuff* puffs = TrailPuffBegin();
    bool blending = false;
    for (int i = 0, slots = TrailPuffSlots(); i < slots; ++i) {
        const TrailPuff& puff = puffs[i];
        if (puff.over != over)
            continue;
        const float age = (now - puff.born) / puff.life;
        if (age < 0.f || age >= 1.f)
            continue;
        if (!blending) {
            BeginBlendMode(BLEND_ADDITIVE);
            blending = true;
        }
        const float spread = (Hash01(puff.seed + 1) - .5f) * 2.f;
        const float scale = puff.scale0 + (puff.scale1 - puff.scale0) * age;
        const float rad = puff.angleDeg * DEG2RAD;
        // drift sideways and backwards so the trail fans out instead of lining up
        const float drift = age * 14.f * units * puff.scale0 / .65f;
        const Vector2 at{puff.x + (std::cos(rad) * spread * .9f - std::sin(rad)) * drift,
                         puff.y + (std::sin(rad) * spread * .9f + std::cos(rad)) * drift};
        const Rectangle src = GetTrailAtlasSource(puff.look, puff.seed);
        const float w = src.width * units * scale, h = src.height * units * scale;
        const uint8_t alpha = static_cast<uint8_t>(puff.alpha0 * (1.f - age));
        DrawTexturePro(atlas, src, {at.x, at.y, w, h}, {w * .5f, h * .5f}, puff.angleDeg, {255, 255, 255, alpha});
    }
    if (blending)
        EndBlendMode();
}

// Engine exhaust: the long plume sprite behind each engine socket, `plumeScale` times its native size, in the hull's
// own trail colour, dropping embers in `style`. Idle flames are part of the hull sheets; this is only drawn while a
// ship moves or dashes.
void DrawEnginePlume(SpriteType type, uint32_t variant, Vector2 center, float angleDeg, float plumeScale, uint8_t alpha,
                     uint64_t entityId, const TrailStyle& style) {
    const Texture2D atlas = GetTrailAtlas();
    const auto layout = GetShipEngineLayout(type, variant);
    if (!atlas.id || !layout.count || plumeScale <= 0.f || !EngineTrailsOn())
        return;
    const uint8_t look = GetTrailAtlasRow(type, variant);
    const float units = SpriteUnitsPerTexel();
    const float a = angleDeg * DEG2RAD;
    const Vector2 right{std::cos(a), std::sin(a)}, back{-std::sin(a), std::cos(a)};
    for (int i = 0; i < layout.count; ++i) {
        const auto& socket = layout.sockets[i];
        // The plume art has its root 8 texels ahead of the sprite centre.
        const float across = socket.dx * units, behind = (socket.dy + 8.f * plumeScale) * units;
        const Vector2 c{center.x + across * right.x + behind * back.x, center.y + across * right.y + behind * back.y};
        const Rectangle src = GetTrailAtlasSource(look, i + 1);
        const float w = src.width * units * plumeScale, h = src.height * units * plumeScale;
        DrawTexturePro(atlas, src, {c.x, c.y, w, h}, {w * .5f, h * .5f}, angleDeg, {255, 255, 255, alpha});
        DropTrailPuff(look, SocketPhaseSeed(entityId, i), c, angleDeg, style);
    }
}

struct PlayerPose {
    PlayerShipId id;
    SpriteType type;
    uint32_t variant;
    float angle, speed;
    bool dashing;
};

PlayerPose ResolvePlayerPose(flecs::entity e) {
    const auto* velocity = e.try_get<VelocityComponent>();
    const auto* dash = e.try_get<DashState>();
    const float speed = velocity ? std::hypot(velocity->vx, velocity->vy) : 0.f;
    float angle = speed > .01f ? std::atan2(velocity->vy, velocity->vx) * RAD2DEG + 90.f : 0.f;
    if (speed < 1.f && dash)
        angle = std::atan2(dash->lastDirY, dash->lastDirX) * RAD2DEG + 90.f;
    const auto* playerSelection = e.try_get<PlayerShipSelection>();
    const auto playerId = playerSelection ? playerSelection->id : PlayerShipId::Vanguard;
    const SpriteType playerType = playerId == PlayerShipId::Lancer       ? SpriteType::PlayerLancer
                                  : playerId == PlayerShipId::Demolisher ? SpriteType::PlayerDemolisher
                                                                         : SpriteType::PlayerVanguard;
    const auto playerVariant = ResolveStableSpriteVariant(e.id(), playerType, GetSpriteVariantCount(playerType));
    return {playerId, playerType, playerVariant, angle, speed, dash && dash->isActive};
}

// Cruise exhaust (under the world sprites) once the player moves faster than a fraction of top speed.
void DrawPlayerCruisePlume(flecs::entity e, Vector2 center, uint8_t alpha) {
    const PlayerPose pose = ResolvePlayerPose(e);
    const auto* stats = e.try_get<PlayerStats>();
    if (pose.dashing || !stats || stats->speed <= 0.f)
        return;
    const float ratio = pose.speed / stats->speed;
    if (ratio < kPlayerCruiseThreshold)
        return;
    const float scale = kPlayerCruisePlumeScale0 +
                        (kPlayerCruisePlumeScale1 - kPlayerCruisePlumeScale0) * std::clamp(ratio, 0.f, 1.f);
    DrawEnginePlume(pose.type, pose.variant, center, pose.angle, scale,
                    static_cast<uint8_t>(kPlayerCruisePlumeAlpha * alpha / 255.f), e.id(), kPlayerCruiseTrail);
}

Texture2D GemTexture(uint8_t spriteType) {
    static Texture2D t1{}, t2{}, t3{};
    if (!t1.id) {
        t1 = GetPresentationTexture(PresentationArt::XPGem);
        t2 = GetPresentationTexture(PresentationArt::XPGemT2);
        t3 = GetPresentationTexture(PresentationArt::XPGemT3);
    }
    return spriteType == static_cast<uint8_t>(SpriteType::GemT3)   ? t3
           : spriteType == static_cast<uint8_t>(SpriteType::GemT2) ? t2
                                                                   : t1;
}

const char* VfxCueSheet(VfxCueLook look) {
    switch (look) {
    case VfxCueLook::ShatterSteel:
        return "vfx_enemy_shatter_steel";
    case VfxCueLook::ShatterRust:
        return "vfx_enemy_shatter_rust";
    case VfxCueLook::ShatterToxic:
        return "vfx_enemy_shatter_toxic";
    case VfxCueLook::ShatterViolet:
        return "vfx_enemy_shatter_violet";
    case VfxCueLook::AbsorbTeal:
        return "vfx_gem_absorb_teal";
    case VfxCueLook::AbsorbHeal:
        return "vfx_gem_absorb_heal";
    case VfxCueLook::AbsorbGold:
        return "vfx_gem_absorb_gold";
    default:
        return "";
    }
}

void DrawVfxCues(float cx, float cy, float hw, float hh) {
    struct PendingBlast {
        Vector2 pos;
        float radius;
        float progress;
        Color tone;
    };
    static std::vector<PendingBlast> s_blasts;
    s_blasts.clear();

    const VfxCue* cues = VfxCueBegin();
    for (int n = 0, count = VfxCueSize(); n < count; ++n) {
        const VfxCue& cue = cues[n];
        const float ratio = cue.duration > 0.f ? cue.remaining / cue.duration : 1.f;
        const bool visible = std::abs(cue.x - cx) < hw + 180 && std::abs(cue.y - cy) < hh + 180;
        if (!visible || !static_cast<uint8_t>(255.f * ratio))
            continue;
        const float progress = cue.duration > 0 ? 1 - cue.remaining / cue.duration : 1;
        switch (cue.look) {
        case VfxCueLook::BossBlast: {
            const float age = cue.duration - cue.remaining;
            for (int i = 0; i < 3; i++) {
                const float k = (age - i * .12f) / .65f;
                if (k >= 0 && k < 1)
                    s_blasts.push_back({{cue.x + (i - 1) * cue.size * .4f, cue.y + (i % 2) * cue.size * .3f},
                                        200.f, k, {255, 160, 65, 255}});
            }
            break;
        }
        case VfxCueLook::WeaponVanish: {
            const auto t = GetWeaponIcon(cue.weaponDefId);
            const float size = cue.size * (1 - progress * .15f);
            if (t.id)
                DrawTexturePro(t, {0, 0, (float)t.width, (float)t.height}, {cue.x, cue.y, size, size},
                               {size * .5f, size * .5f}, 0, Fade(WHITE, 1 - progress));
            break;
        }
        default:
            DrawSpriteProgress(GetPixelVfx(VfxCueSheet(cue.look)), {cue.x, cue.y}, progress);
            break;
        }
    }

    // Emit all PhysicalExplosion blasts together in one texture batch.
    for (const auto& b : s_blasts)
        visual::Blast(b.pos, b.radius, b.progress, b.tone);
}

} // namespace

void ResetWorldEntityRenderState() {
    s_visualClock = s_prevVisualClock = 0;
    ClearEngineTrail();
}
float WorldVisualTime() {
    return static_cast<float>(s_visualClock);
}

void BeginWorldVisualFrame(float simulationDt) {
    s_prevVisualClock = s_visualClock;
    s_visualClock += std::clamp(simulationDt, 0.f, kMaxFrameStepSeconds);
}
void DrawWorldEntities(const QSprite& qSprite, const QCircle& qCircle, float cx, float cy, float hw, float hh) {
    auto visible = [&](const TransformComponent& p, float size) {
        return std::abs(p.x - cx) < hw + size && std::abs(p.y - cy) < hh + size;
    };

    struct SpriteDrawCmd {
        Texture2D tex;
        Rectangle src;
        float x, y, w, h, angle;
        Color tint;
        uint8_t layer;
    };
    struct BossHpBarCmd {
        float x, y, width, frac;
        unsigned char alpha;
    };
    struct DeferredPlayer {
        flecs::entity e;
        TransformComponent p;
        RenderComponent r;
        SpriteComponent sprite;
    };

    static std::vector<SpriteDrawCmd> s_spriteDraws;
    static std::vector<SpriteDrawCmd> s_overlayDraws;
    static std::vector<Rectangle> s_cargoDots;
    static std::vector<BossHpBarCmd> s_bossBars;
    static std::vector<DeferredPlayer> s_deferredPlayers;
    static std::vector<EnemyTrailCmd> s_enemyTrails;
    s_enemyTrails.clear();
    s_spriteDraws.clear();
    s_overlayDraws.clear();
    s_cargoDots.clear();
    s_bossBars.clear();
    s_deferredPlayers.clear();

    auto pushHull = [](std::vector<SpriteDrawCmd>& dst, Texture2D texture, Vector2 center, float halfSize,
                       float degrees, Color tint, uint8_t layer, uint64_t entityId = 0, int clip = -1) {
        if (!texture.id || halfSize <= 0.f)
            return;
        const SpriteQuad q = ResolveSpriteQuad(texture, halfSize, entityId, clip);
        dst.push_back({texture, q.src, center.x, center.y, q.width, q.height, degrees, tint, layer});
    };

    const Texture2D xpGemTex = GetPresentationTexture(PresentationArt::XPGem);
    const Texture2D hostileBulletTex = GetHostileProjectilePresentation();
    const Texture2D shortBoltTex = GetPresentationTexture(PresentationArt::ShortBolt);
    const float visualTime = WorldVisualTime();

    // A ship with no velocity (parked, winding up, just spawned) keeps its nose toward the player instead of
    // snapping to "up".
    auto headingDegrees = [](flecs::entity e, const TransformComponent& p, const VelocityComponent* v) {
        if (v && std::hypot(v->vx, v->vy) > .01f)
            return std::atan2(v->vy, v->vx) * RAD2DEG + 90.f;
        if (!e.has<EnemyTag>())
            return 0.f;
        return std::atan2(gPlayerY - p.y, gPlayerX - p.x) * RAD2DEG + 90.f;
    };

    auto collectSpriteEntity = [&](flecs::entity e, const TransformComponent& p, const RenderComponent& r,
                                   const SpriteComponent& sprite) {
        if (sprite.type == static_cast<uint8_t>(SpriteType::Carrier) ||
            sprite.type == static_cast<uint8_t>(SpriteType::Toxic) ||
            sprite.type == static_cast<uint8_t>(SpriteType::Bomber) ||
            sprite.type == static_cast<uint8_t>(SpriteType::Sonic)) {
            const auto type = static_cast<SpriteType>(sprite.type);
            const auto variant = ResolveStableSpriteVariant(e.id(), type, GetSpriteVariantCount(type));
            const auto* v = e.try_get<VelocityComponent>();
            const auto* state = e.try_get<SpecialEnemyState>();
            float angleDeg = headingDegrees(e, p, v);
            if (state && state->tuning.kind == EnemyMechanic::Carrier)
                angleDeg = state->facing * RAD2DEG + 90.f;
            else if (state && state->armed && state->tuning.kind == EnemyMechanic::Bomber)
                angleDeg = std::atan2(state->lungeY, state->lungeX) * RAD2DEG + 90.f; // locked lunge heading
            if (!state)
                return;
            auto tex = GetSpriteVariantTexture(type, variant);
            if (!tex.id)
                tex = gSpriteTextures[static_cast<int>(type)];
            if (!tex.id)
                return;
            // Bomber and Carrier pick a clip from their state; Sonic gets a fixed-size charge ring on its hull.
            int clip = -1;
            if (type == SpriteType::Bomber)
                clip = GetSpriteClip(tex, state->armed ? "charge" : "idle");
            else if (type == SpriteType::Carrier)
                clip = GetSpriteClip(tex, state->carrying && state->winding ? "windup"
                                          : state->carrying                 ? "carry"
                                                                            : "idle");
            pushHull(s_spriteDraws, tex, {p.x, p.y}, r.size, angleDeg, {255, 255, 255, r.a}, 1, e.id(), clip);
            if (IsEnemySurging(e)) {
                const float trailDeg = type == SpriteType::Bomber && state->lunging
                                           ? std::atan2(state->lungeY, state->lungeX) * RAD2DEG + 90.f
                                           : angleDeg;
                s_enemyTrails.push_back({type, variant, e.id(), {p.x, p.y}, trailDeg, r.a, 0, false});
            }
            if (const Color overlay = HullOverlay(e); overlay.a)
                pushHull(s_overlayDraws, tex, {p.x, p.y}, r.size, angleDeg, Fade(overlay, r.a / 255.f), 1, e.id(), clip);
            if (type == SpriteType::Sonic && state->stopped && state->timer < .6f) {
                const Texture2D fx = GetPresentationTexture(PresentationArt::SonicFx);
                pushHull(s_spriteDraws, fx, {p.x, p.y}, 1.f, 0.f, {255, 255, 255, r.a}, 2, e.id(), GetSpriteClip(fx, "charge"));
            }
            return;
        }
        if (sprite.type == static_cast<uint8_t>(SpriteType::Collector)) {
            const auto type = static_cast<SpriteType>(sprite.type);
            const auto variant = ResolveStableSpriteVariant(e.id(), type, GetSpriteVariantCount(type));
            const auto* v = e.try_get<VelocityComponent>();
            const float rotation = headingDegrees(e, p, v);
            auto collectorTexture = GetSpriteVariantTexture(type, variant);
            if (!collectorTexture.id)
                collectorTexture = gSpriteTextures[static_cast<int>(type)];
            pushHull(s_spriteDraws, collectorTexture, {p.x, p.y}, r.size, rotation, {255, 255, 255, r.a}, 1, e.id());
            if (const Color overlay = HullOverlay(e); overlay.a)
                pushHull(s_overlayDraws, collectorTexture, {p.x, p.y}, r.size, rotation, Fade(overlay, r.a / 255.f), 1, e.id());
            if (const auto* cargo = e.try_get<CollectorState>(); cargo && !cargo->gems.empty()) {
                const int count = static_cast<int>(std::min<size_t>(cargo->gems.size(), 3));
                const float a = rotation * DEG2RAD;
                const float ca = std::cos(a), sa = std::sin(a);
                const float dot = SpriteUnitsPerTexel() * 2.f;
                for (int i = 0; i < count; ++i) {
                    const float x = (i - (count - 1) * .5f) * dot * 2.f, y = dot;
                    s_cargoDots.push_back({p.x + x * ca - y * sa - dot * .5f, p.y + x * sa + y * ca - dot * .5f, dot, dot});
                }
            }
            return;
        }
        if (sprite.type >= static_cast<uint8_t>(SpriteType::GemT1) &&
            sprite.type <= static_cast<uint8_t>(SpriteType::GemT3)) {
            pushHull(s_spriteDraws, GemTexture(sprite.type), {p.x, p.y}, 1.f, 0.f, {255, 255, 255, r.a}, 0, e.id());
            return;
        }
        const auto* velocity = e.try_get<VelocityComponent>();
        float angle = headingDegrees(e, p, velocity);
        if (IsBullet(sprite.type)) {
            const bool enemy = sprite.type == static_cast<uint8_t>(SpriteType::BulletEnemy);
            if (enemy) {
                const Texture2D bullet = enemyBulletTexture(sprite.variant, hostileBulletTex);
                // A Split bullet stays round and blinks gently through its last moments (on top of the
                // sprite's own pulse), so the break-up is never a surprise.
                uint8_t bulletAlpha = r.a;
                if (const auto* spray = e.try_get<SprayBulletData>();
                    spray && spray->kind == SprayBulletKind::Split && !spray->child && spray->lifetime < 0.6f &&
                    static_cast<int>(visualTime * 14.f) % 2 == 0)
                    bulletAlpha = static_cast<uint8_t>(r.a * 0.55f);
                pushHull(s_spriteDraws, bullet, {p.x, p.y}, 1.f, angle, {255, 255, 255, bulletAlpha}, 2, e.id());
                return;
            }
            int family = -1;
            if (sprite.type >= static_cast<uint8_t>(SpriteType::Bullet0) &&
                sprite.type <= static_cast<uint8_t>(SpriteType::Bullet7))
                family = sprite.type - static_cast<uint8_t>(SpriteType::Bullet0);
            else if (sprite.type >= static_cast<uint8_t>(SpriteType::BulletU0) &&
                     sprite.type <= static_cast<uint8_t>(SpriteType::BulletU7))
                family = sprite.type - static_cast<uint8_t>(SpriteType::BulletU0);
            if (family == 6)
                return; // Moving lure hardware is drawn once by DrawEffectFields.
            const bool ultimate = sprite.type >= static_cast<uint8_t>(SpriteType::BulletU0) &&
                                  sprite.type <= static_cast<uint8_t>(SpriteType::BulletU7);
            const auto texture = family >= 0 ? GetWeaponProjectilePresentation(family, ultimate) : shortBoltTex;
            // Black hole shots spin; every other shot is drawn at native size along its heading.
            const float facing = family == 7 ? visualTime * (ultimate ? 120.f : 65.f) : angle;
            pushHull(s_spriteDraws, texture, {p.x, p.y}, 1.f, facing, {255, 255, 255, r.a}, 2, e.id());
            return;
        }
        if (const auto* bas = e.try_get<BossAbilitySet>(); bas && (bas->chargeTimer > 0 || bas->isCharging))
            angle = std::atan2(bas->chargeDirY, bas->chargeDirX) * RAD2DEG + 90.f;
        if (sprite.type == static_cast<uint8_t>(SpriteType::Gamma)) {
            if (const auto* ai = e.try_get<AIState>())
                angle = std::atan2(ai->rangedAimY, ai->rangedAimX) * RAD2DEG + 90.f;
        }
        const auto type = static_cast<SpriteType>(sprite.type);
        uint32_t variant = ResolveStableSpriteVariant(e.id(), type, GetSpriteVariantCount(type));
        uint32_t tier = 0;
        if (type == SpriteType::Boss) {
            // Tier sheets are 56, 68, 80, 92 and 104 texels across; a boss is drawn about `size` texels across.
            tier = static_cast<uint32_t>(std::clamp(std::lround((r.size - 56.f) / 12.f), 0l, 4l));
            variant = tier * 2u + ResolveStableSpriteVariant(e.id(), type, 2u);
        }
        Texture2D tex = GetSpriteVariantTexture(type, variant);
        if (!tex.id)
            tex = gSpriteTextures[sprite.type];
        if (!tex.id)
            return;
        const bool ship = IsShip(sprite.type);
        const bool pickup = sprite.type == static_cast<uint8_t>(SpriteType::HealthPickup) ||
                            sprite.type == static_cast<uint8_t>(SpriteType::Magnet);
        // Sheets are drawn at their own pixel size: `size` only matters for static sprites (rocks), the boss tier and the boss bar.
        const float size = r.size;
        const Color tint = (ship || pickup) ? Color{255, 255, 255, r.a} : Color{r.r, r.g, r.b, r.a};
        pushHull(s_spriteDraws, tex, {p.x, p.y}, size, ship ? angle : 0.f, tint, pickup ? 0 : 1, e.id());
        if (ship) {
            if (IsEnemySurging(e))
                s_enemyTrails.push_back({type, variant, e.id(), {p.x, p.y}, angle, r.a, tier, type == SpriteType::Boss});
            if (const Color overlay = HullOverlay(e); overlay.a)
                pushHull(s_overlayDraws, tex, {p.x, p.y}, size, angle, Fade(overlay, r.a / 255.f), 1, e.id());
            if (e.has<BossTag>()) {
                if (const auto* hp = e.try_get<HPComponent>(); hp && hp->max > 0 && hp->current > 0) {
                    const float width = std::clamp(size * 1.8f, 110.f, 190.f);
                    s_bossBars.push_back(
                        {p.x - width * .5f, p.y - size - 16.f, width, std::clamp(hp->current / hp->max, 0.f, 1.f), r.a});
                }
            }
        }
    };

    qSprite.each([&](flecs::entity e, const TransformComponent& p, const RenderComponent& r,
                     const SpriteComponent& sprite) {
        if (!visible(p, r.size * 3) || sprite.type >= kSpriteTypeCount || !r.a)
            return;
        if (e.has<PlayerTag>()) {
            s_deferredPlayers.push_back({e, p, r, sprite});
            return;
        }
        collectSpriteEntity(e, p, r, sprite);
    });

    // Batched world sprites sorted by (layer, texture.id) to minimize GPU batch flushes.
    if (s_spriteDraws.size() > 1) {
        std::sort(s_spriteDraws.begin(), s_spriteDraws.end(), [](const SpriteDrawCmd& a, const SpriteDrawCmd& b) {
            if (a.layer != b.layer)
                return a.layer < b.layer;
            return a.tex.id < b.tex.id;
        });
    }
    for (const auto& t : s_enemyTrails) {
        const float scale = t.boss ? kBossChargePlumeScale + kBossChargePlumeScalePerTier * t.tier : kEnemySurgePlumeScale;
        const float alpha = (t.boss ? kBossChargePlumeAlpha : kEnemySurgePlumeAlpha) * t.alpha / 255.f;
        DrawEnginePlume(t.type, t.variant, t.center, t.angle, scale, static_cast<uint8_t>(alpha), t.id,
                        t.boss ? kBossChargeTrail : kEnemySurgeTrail);
    }
    for (const auto& dp : s_deferredPlayers)
        DrawPlayerCruisePlume(dp.e, {dp.p.x, dp.p.y}, dp.r.a);
    DrawTrailPuffs(false);
    for (const auto& cmd : s_spriteDraws) {
        DrawTexturePro(cmd.tex, cmd.src, {cmd.x, cmd.y, cmd.w, cmd.h}, {cmd.w * .5f, cmd.h * .5f}, cmd.angle, cmd.tint);
    }
    for (const auto& dot : s_cargoDots)
        DrawRectangleRec(dot, {99, 233, 201, 255});

    // 4. All enemy/boss HullOverlays in ONE single additive batch, sorted by texture.id.
    if (!s_overlayDraws.empty()) {
        if (s_overlayDraws.size() > 1) {
            std::sort(s_overlayDraws.begin(), s_overlayDraws.end(),
                      [](const SpriteDrawCmd& a, const SpriteDrawCmd& b) { return a.tex.id < b.tex.id; });
        }
        BeginBlendMode(BLEND_ADDITIVE);
        for (const auto& cmd : s_overlayDraws) {
            DrawTexturePro(cmd.tex, cmd.src, {cmd.x, cmd.y, cmd.w, cmd.h}, {cmd.w * .5f, cmd.h * .5f}, cmd.angle,
                           cmd.tint);
        }
        EndBlendMode();
    }

    // 5. Deferred Player(s) drawn on top of enemies and bullets.
    for (const auto& dp : s_deferredPlayers) {
        const PlayerPose pose = ResolvePlayerPose(dp.e);
        const float angle = pose.angle, size = dp.r.size;
        DrawTrailPuffs(true);
        if (pose.dashing)
            DrawEnginePlume(pose.type, pose.variant, {dp.p.x, dp.p.y}, angle,
                            kPlayerDashPlumeScale, dp.r.a, dp.e.id(), kPlayerDashTrail);
        DrawPlayerAura(dp.e, {dp.p.x, dp.p.y}, size);
        const auto playerTexture = GetPlayerShipPreviewTexture(pose.id, pose.variant);
        DrawHullSprite(playerTexture, {dp.p.x, dp.p.y}, size, angle, {255, 255, 255, dp.r.a}, dp.e.id());
        if (const Color overlay = HullOverlay(dp.e); overlay.a) {
            BeginBlendMode(BLEND_ADDITIVE);
            DrawHullSprite(playerTexture, {dp.p.x, dp.p.y}, size, angle, Fade(overlay, dp.r.a / 255.f));
            EndBlendMode();
        }
    }

    // 6. Boss HP bars drawn last so they never break texture batching.
    for (const auto& bar : s_bossBars) {
        DrawRectangleRec({bar.x - 2, bar.y - 2, bar.width + 4, 9}, {5, 13, 24, bar.alpha});
        DrawRectangleRec({bar.x, bar.y, bar.width, 5}, {63, 44, 57, bar.alpha});
        DrawRectangleRec({bar.x, bar.y, bar.width * bar.frac, 5}, {255, 177, 71, bar.alpha});
    }

    qCircle.each([&](const TransformComponent& p, const RenderComponent& r) {
        if (visible(p, 180) && r.a)
            DrawCircleV({p.x, p.y}, r.size, {r.r, r.g, r.b, r.a});
    });
    DrawVfxCues(cx, cy, hw, hh);
}

void DrawPickupGlows(const QWeaponEnt& qWeaponEnt, const QHealthEnt& qHealth, const QMagnetEnt& qMagnet, float cx,
                     float cy, float hw, float hh) {
    static Texture2D gold{}, heal{}, ion{};
    if (!gold.id) {
        gold = GetPixelVfx("vfx_pickup_glow_gold");
        heal = GetPixelVfx("vfx_pickup_glow_heal");
        ion = GetPixelVfx("vfx_pickup_glow_ion");
    }
    const float margin = 48.f * SpriteUnitsPerTexel();
    auto visible = [&](const TransformComponent& pos) {
        return std::abs(pos.x - cx) <= hw + margin && std::abs(pos.y - cy) <= hh + margin;
    };
    qWeaponEnt.each([&](flecs::entity e, const TransformComponent& pos, const RenderComponent&, const WeaponPickupData&) {
        if (visible(pos))
            DrawHullSprite(gold, {pos.x, pos.y}, 1.f, 0.f, WHITE, e.id());
    });
    qHealth.each([&](flecs::entity e, const TransformComponent& pos, const RenderComponent&) {
        if (visible(pos))
            DrawHullSprite(heal, {pos.x, pos.y}, 1.f, 0.f, WHITE, e.id());
    });
    qMagnet.each([&](flecs::entity e, const TransformComponent& pos, const RenderComponent&) {
        if (visible(pos))
            DrawHullSprite(ion, {pos.x, pos.y}, 1.f, 0.f, WHITE, e.id());
    });
}

void DrawWeaponPickups(const QWeaponEnt& qWeaponEnt, float cx, float cy, float hw, float hh) {
    const float minX = cx - hw;
    const float maxX = cx + hw;
    const float minY = cy - hh;
    const float maxY = cy + hh;

    qWeaponEnt.each([&](const TransformComponent& pos, const RenderComponent& render, const WeaponPickupData& wpd) {
        const float margin = render.size;
        if (pos.x < minX - margin || pos.x > maxX + margin)
            return;
        if (pos.y < minY - margin || pos.y > maxY + margin)
            return;

        const Texture2D icon = GetWeaponIcon(wpd.defId);
        if (icon.id != 0) {
            // The 24 px icon is drawn whole texels (no pulse scaling) so it stays crisp.
            const float drawDiam = icon.width * SpriteUnitsPerTexel();
            const Rectangle src = {0.f, 0.f, (float)icon.width, (float)icon.height};
            const Rectangle dst = {pos.x - drawDiam * .5f, pos.y - drawDiam * .5f, drawDiam, drawDiam};
            DrawTexturePro(icon, src, dst, {0.f, 0.f}, 0.f, WHITE);
        }
    });
}

void DrawDamageTexts(const QDamageText& qDamageText) {
    const VFXConfigData& vfx = gDataRegistry.getVFX();
    const float units = SpriteUnitsPerTexel();
    struct DamageDrawItem {
        uint64_t id = 0;
        char text[32] = {};
        Vector2 pos{};
        float age = 0.f;
        float fontSize = 0.f;
        float reservedFontSize = 0.f;
        int px = 12;
        unsigned char alpha = 0;
        Color color{};
        Color outline{};
        bool playerHit = false;
        bool crit = false;
    };
    static std::vector<DamageDrawItem> items;
    items.clear();

    qDamageText.each([&](flecs::entity e, const TransformComponent& pos, const DamageTextData& dtd) {
        if (!std::isfinite(dtd.amount) || dtd.amount <= 0.f || !std::isfinite(pos.x) || !std::isfinite(pos.y) ||
            !std::isfinite(dtd.lifetime) || !std::isfinite(dtd.maxLifetime))
            return;

        // Fade out
        float ratio = (dtd.maxLifetime > 0.f) ? (dtd.lifetime / dtd.maxLifetime) : 1.f;
        unsigned char alpha = static_cast<unsigned char>(255.f * std::sqrt(std::clamp(ratio, 0.f, 1.f)));

        // Crits "pop": start at peak scale and ease-out back to 1.0 over the
        // configured pop duration; normal hits render at scale 1.0.
        float curScale = 1.f;
        if (dtd.crit) {
            float age = dtd.maxLifetime - dtd.lifetime;
            float pop = vfx.damageTextCritPopDuration;
            float t = (pop > 0.f) ? std::min(age / pop, 1.f) : 1.f;
            // Ease-out-back: decelerate from peak toward 1.0 and undershoot
            // slightly before settling, so the crit "snaps" and bounces instead
            // of sliding linearly back to size.
            const float c1 = 1.70158f;
            const float c3 = c1 + 1.f;
            float inv = 1.f - t;
            float ease = 1.f - c3 * inv * inv * inv + c1 * inv * inv; // ease-out-back
            curScale = dtd.scale + (1.f - dtd.scale) * ease;
        }

        const bool playerHit =
            dtd.r == vfx.playerDmgTextR && dtd.g == vfx.playerDmgTextG && dtd.b == vfx.playerDmgTextB;
        const bool emphasized = dtd.crit || playerHit;
        Color color = {dtd.r, dtd.g, dtd.b, alpha};
        // Whole-pixel font sizes only: 12 px normal, 16 px player hit, 20 px crit.
        const int px = dtd.crit ? 20 : playerHit ? 16 : 12;
        const float fontSize = px * units;

        // Keep sub-point hits from being presented as zero damage.
        char textBuf[32] = {};
        if (dtd.amount < 1.f) {
            std::memcpy(textBuf, "<1", sizeof("<1"));
        } else if (static_cast<double>(dtd.amount) < static_cast<double>(std::numeric_limits<int>::max())) {
            snprintf(textBuf, sizeof(textBuf), "%d", static_cast<int>(dtd.amount));
        } else {
            snprintf(textBuf, sizeof(textBuf), "%.0f", static_cast<double>(dtd.amount));
        }
        Color outline{4, 7, 16, static_cast<unsigned char>(static_cast<float>(alpha) * (emphasized ? .9f : .75f))};

        // Reserve the peak crit footprint so the layout does not jump as its
        // pop animation eases down. The actual number is still drawn at its
        // animated size and keeps its original transform/lifetime.
        const float reservedFontSize = fontSize;
        DamageDrawItem item_{};
        item_.id = static_cast<uint64_t>(e.id());
        static_assert(sizeof(item_.text) == sizeof(textBuf), "damage text buffers must have one size");
        std::memcpy(item_.text, textBuf, sizeof(item_.text));
        item_.pos = {pos.x, pos.y};
        item_.age = dtd.maxLifetime - dtd.lifetime;
        item_.fontSize = fontSize;
        item_.px = px;
        item_.reservedFontSize = reservedFontSize;
        item_.alpha = alpha;
        item_.color = color;
        item_.outline = outline;
        item_.playerHit = playerHit;
        item_.crit = dtd.crit;
        items.push_back(item_);
    });

    // Give player hits and critical hits first access to the finite local
    // label budget, then keep surviving labels stable by age.
    if (items.size() > 1) {
        std::stable_sort(items.begin(), items.end(), [](const DamageDrawItem& a, const DamageDrawItem& b) {
            const int aPriority = a.playerHit ? 2 : (a.crit ? 1 : 0);
            const int bPriority = b.playerHit ? 2 : (b.crit ? 1 : 0);
            if (aPriority != bPriority)
                return aPriority > bPriority;
            if (a.age != b.age)
                return a.age > b.age;
            return a.id < b.id;
        });
    }

    static const std::vector<Vector2> offsets = []() {
        std::vector<Vector2> v{{0.f, 0.f}};
        constexpr int kMaxLayoutRing = 4;
        constexpr float kLayoutStep = 8.f;
        constexpr float kMaxOffsetDistSq = 40.f * 40.f;
        for (int ring = 1; ring <= kMaxLayoutRing; ++ring) {
            for (int y = -ring; y <= ring; ++y) {
                for (int x = -ring; x <= ring; ++x) {
                    if (std::max(std::abs(x), std::abs(y)) == ring) {
                        const float ox = x * kLayoutStep;
                        const float oy = y * kLayoutStep;
                        if (ox * ox + oy * oy <= kMaxOffsetDistSq) {
                            v.push_back({ox, oy});
                        }
                    }
                }
            }
        }
        return v;
    }();

    struct PlacedDamageRect {
        float minX, minY, maxX, maxY;
    };
    static std::vector<PlacedDamageRect> placed;
    placed.clear();
    constexpr float kGapX = 3.f;
    constexpr float kGapY = 2.f;
    constexpr size_t kNormalLabelBudget = 24;
    constexpr size_t kPriorityLabelBudget = 8;
    size_t normalLabels = 0;
    size_t priorityLabels = 0;
    for (auto& item : items) {
        const bool priority = item.playerHit || item.crit;
        if (priority) {
            if (priorityLabels >= kPriorityLabelBudget)
                continue;
        } else if (normalLabels >= kNormalLabelBudget) {
            continue;
        }

        // Defer MeasureTextEx until here: only measure labels that have budget to be placed.
        const Vector2 measured = MeasureTextEx(visual::PixelFont(item.px), item.text, item.reservedFontSize, units);
        const float reservedWidth = measured.x;
        const float reservedHeight = measured.y;

        Vector2 textPos = item.pos;
        bool found = false;
        for (const Vector2 offset : offsets) {
            const float x = item.pos.x + offset.x;
            const float y = item.pos.y + offset.y;
            const float xMax = x + reservedWidth + kGapX;
            const float yMax = y + reservedHeight + kGapY;

            bool collides = false;
            for (const auto& other : placed) {
                if (x < other.maxX && xMax > other.minX && y < other.maxY && yMax > other.minY) {
                    collides = true;
                    break;
                }
            }
            if (!collides) {
                textPos = {x, y};
                found = true;
                break;
            }
        }
        if (!found)
            continue;

        placed.push_back({textPos.x, textPos.y, textPos.x + reservedWidth + kGapX, textPos.y + reservedHeight + kGapY});
        const Font font = visual::PixelFont(item.px);
        DrawTextEx(font, item.text, {textPos.x + units, textPos.y + units}, item.fontSize, units, item.outline);
        DrawTextEx(font, item.text, textPos, item.fontSize, units, item.color);
        if (priority)
            ++priorityLabels;
        else
            ++normalLabels;
    }
}
