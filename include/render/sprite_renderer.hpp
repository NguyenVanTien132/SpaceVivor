#pragma once
#include "components/player_ship.hpp"
#include <raylib.h>
#include "render/sprite_anim.hpp"
#include <cstdint>

enum class SpriteType : uint8_t {
    Player = 0,
    Mimic,
    Beta,
    Gamma,
    Hollow,
    Boss,
    GemT1,
    GemT2,
    GemT3,
    Bullet, // generic renderer family (no per-slot texture upload)
    HealthPickup,
    Magnet,
    // Per-weapon renderer families (normal ids 0-7). Short Gun uses shared
    // authored raster art; the other families retain explicit renderer paths.
    Bullet0,
    Bullet1,
    Bullet2,
    Bullet3,
    Bullet4,
    Bullet5,
    Bullet6,
    Bullet7,
    // Per-weapon ultimate bullets (ids 20-27).
    BulletU0,
    BulletU1,
    BulletU2,
    BulletU3,
    BulletU4,
    BulletU5,
    BulletU6,
    BulletU7,
    // Shared projectile art for bosses and any ranged enemy archetype.
    BulletEnemy,
    // Class-specific player hulls shared by the menu preview and combat.
    PlayerVanguard,
    PlayerLancer,
    PlayerDemolisher,
    Asteroid,
    Collector,
    Carrier,
    Toxic,
    Bomber,
    Sonic,
    COUNT
};
constexpr int kSpriteTypeCount = static_cast<int>(SpriteType::COUNT);

extern Texture2D gSpriteTextures[kSpriteTypeCount];

bool LoadSpriteTextureStep(int i);
void UnloadSpriteTextures();
// Shared VFX upload, owned by the same cache and startup/shutdown lifecycle.
Texture2D GetPoisonSmokeTexture();

// Authored art used by the presentation layer. Owned by the sprite cache,
// preloaded at startup, cleared on unload; never substitutes generated geometry.
enum class PresentationArt {
    XPGem,
    ShortBolt,
    ProximityMine,
    EnginePlume,
    ScatterPellet,
    PiercingBolt,
    BombProjectile,
    FragmentProjectile,
    RicochetProjectile,
    EnemyBullet,
    DecoyBeacon,
    BlackHole,
    PoisonSmoke,
    XPGemT2,
    XPGemT3,
    EnemyBulletMagenta,
    EnemyBulletViolet,
    EnemyBomb,
    BlackHoleFriendly,
    BlackHoleUltimate,
    SonicFx,
    EnemyBulletSlow,
    EnemyBulletSplit,
    EnemyBulletAccel,
    EnemyBulletChild,
    COUNT
};
Texture2D GetPresentationTexture(PresentationArt art);
uint32_t GetPresentationVariantCount(PresentationArt art) noexcept;
// Manifest-semantic projectile lookup. weaponId is the base weapon id 0..7;
// ultimate selects the separately authored 20..27 silhouette. Hostile shots
// use their own authored family and never borrow a player weapon slot.
Texture2D GetWeaponProjectilePresentation(int weaponId, bool ultimate);
Texture2D GetHostileProjectilePresentation();
Rectangle GetSpriteContentRectangle(Texture2D texture);
// Pixel vfx/ui sprite by manifest id (role pixel_vfx), e.g. "vfx_enemy_shatter_rust". {} if unknown.
Texture2D GetPixelVfx(const char* id);
// Index of a named clip on an animated sheet, or -1.
int GetSpriteClip(Texture2D texture, const char* name);
// One-shot blast at native size; radius only picks the small/medium/boss sheet. progress 0..1.
void DrawPhysicalBlast(Vector2 center, float radius, float progress, uint8_t alpha = 255);

// Deterministic per-entity variation selector. Safe to call every frame: the
// same identity/type/seed/count always resolves to the same variant, with no
// random-number state or per-frame tinting involved.
uint32_t ResolveStableSpriteVariant(uint64_t entityIdentity, SpriteType type, uint32_t variantCount,
                                    uint64_t seed = 0) noexcept;

// Nozzle mouth as a texel offset from the frame centre (dx lateral, dy behind),
// loaded from the manifest's engine_sockets.texel_xy so there is one nozzle definition.
struct EngineSocket {
    float dx = 0, dy = 0;
};
struct ShipEngineLayout {
    EngineSocket sockets[3]{};
    int count = 0;
};
uint32_t GetSpriteVariantCount(SpriteType type) noexcept;
Texture2D GetSpriteVariantTexture(SpriteType type, uint32_t variantIndex);
ShipEngineLayout GetShipEngineLayout(SpriteType type, uint32_t variantIndex = 0);

// Every engine plume in one texture, so all trails draw in one batch. Each row is a whole plume sheet:
// rows 0-2 the drawn Vanguard, Lancer and Demolisher dash plumes, row 3 the neutral engine_plume, then one
// copy of the Vanguard plume recoloured to each distinct hull `trail_color` (white core kept).
Texture2D GetTrailAtlas();
// A hull's row: its player plume, its trail_color row, or the neutral row when it has no trail_color.
uint8_t GetTrailAtlasRow(SpriteType type, uint32_t variantIndex = 0);
// Source rectangle of the current plume frame in `row`; `seed` offsets the animation phase like an entity id.
Rectangle GetTrailAtlasSource(uint8_t row, uint64_t seed);

// The preview texture is the same asset drawn for the active player, keeping
// menu identity and in-world silhouette in sync. Current player families are
// single-variant; the optional index keeps variant-aware callers on the same
// shared texture/layout key if a future catalog declares more.
Texture2D GetPlayerShipPreviewTexture(PlayerShipId id, uint32_t variantIndex = 0);

// True if a texture, shared-art family or procedural family was initialized.
// Empty table slots retain readiness for bullet tint/trail compatibility.
bool IsSpriteLoaded(SpriteType type);


// Where and how big to draw a texture. Static sprites: tight alpha bounds scaled so the
// longest visible edge is halfSize*2 (aspect preserved). Animated sheets (manifest "anim"):
// the current frame at native size (1 texel = SpriteUnitsPerTexel() world units), halfSize
// ignored; `entityId` offsets the animation phase and `clip` (-1 = whole sheet) picks a clip.
struct SpriteQuad {
    Rectangle src{};
    float width = 0, height = 0;
};
SpriteQuad ResolveSpriteQuad(Texture2D texture, float halfSize, uint64_t entityId = 0, int clip = -1,
                             float clipStart = 0.f);
const SpriteAnim* GetSpriteAnim(Texture2D texture);
// World units covered by one texel of the pixel-art target (1 / camera zoom).
float SpriteUnitsPerTexel();
// Draw a sheet (or one clip of it) at native size with the frame chosen by progress 0..1 instead of time:
// for one-shots driven by gameplay state (black hole growth, blasts, rock breaking).
void DrawSpriteProgress(Texture2D texture, Vector2 center, float progress, int clip = -1, float degrees = 0.f,
                        Color tint = WHITE);

void DrawHullSprite(Texture2D texture, Vector2 center, float halfSize, float rotationDeg, Color tint,
                    uint64_t entityId = 0, int clip = -1, float clipStart = 0.f);
