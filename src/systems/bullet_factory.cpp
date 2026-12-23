#include "systems/bullet_factory.hpp"

#include "components/combat.hpp"
#include "components/bullet_effects.hpp"
#include "components/physics.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "core/pool_manager.hpp"
#include "core/xorshift64.hpp"
#include "data/data_registry.hpp"
#include "progression/tech_tree.hpp"
#include "render/sprite_renderer.hpp"
#include "systems/audio_system.hpp"
#include "systems/upgrade_bonuses.hpp"

#include <algorithm>
#include <cmath>

namespace {
uint64_t s_factoryRng = 0xB17E5F00D1234567ULL;

// Ship passive / Piercing Rounds: one more target for this bullet.
bool RollPierceProc() {
    const float chance = PierceChance();
    return chance > 0.f && randF(s_factoryRng) < chance;
}

// The effects a weapon definition gives its bullet that SpawnPlayerBullet still adjusts.
// They are kept here because the bullet entity cannot be read back: bullets are spawned
// inside systems, where a component just set is still a deferred command and a recycled
// pool slot still carries the effects of its previous bullet.
struct AttachedEffects {
    int pierce = 0; // 0: the weapon has no Pierce effect
    // Bombs already detonate once and Ricochet bullets already redirect on every hit, so
    // layering pierce onto them would change what the weapon is.
    bool refusesPierceProc = false;
    bool hasCrit = false;
    CriticalHitData crit{};
};

// Sets every effect component except PierceData and CriticalHitData, which the caller
// writes once with their final values.
AttachedEffects AttachEffects(flecs::entity bullet, const WeaponDef& def) {
    const auto& defaults = gDataRegistry.getBulletEffectDefaults();
    AttachedEffects attached;
    for (const EffectDef& effect : def.effects) {
        switch (effect.type) {
        case BulletEffectType::Pierce:
            // Cap at the dedup-set capacity: a bullet can only track kMaxTracked
            // distinct enemies, so "infinite" pierce (e.g. 9999) is bounded to that
            // many real hits instead of turning into a no-damage ghost after 32.
            attached.pierce = std::min(static_cast<int>(effect.p1 > 0.f ? effect.p1 : 1.f), PierceData::kMaxTracked);
            break;
        case BulletEffectType::Ricochet:
            bullet.set<RicochetData>(
                {static_cast<int>(effect.p1 > 0.f ? effect.p1 : 1.f), effect.p2 > 0.f ? effect.p2 : 0.08f, effect.p3});
            attached.refusesPierceProc = true;
            break;
        case BulletEffectType::AOE:
            bullet.set<AOEData>({effect.p1 > 0.f ? effect.p1 : defaults.aoeRadius,
                                 effect.p2 > 0.f ? effect.p2 : defaults.aoeDamageMult, effect.p3 >= 0.5f});
            attached.refusesPierceProc = true;
            break;
        case BulletEffectType::Decoy:
            bullet.set<DecoyData>({effect.p2 > 0.f ? effect.p2 : defaults.decoyAttractRadius});
            bullet.add<DecoyEntityTag>();
            break;
        case BulletEffectType::CriticalHit:
            attached.hasCrit = true;
            attached.crit = {effect.p1 > 0.f ? effect.p1 : defaults.critChance,
                             effect.p2 > 0.f ? effect.p2 : defaults.critMultiplier};
            break;
        case BulletEffectType::BlackHole:
            bullet.set<BlackHoleBulletData>({effect.p1 > 0.f ? effect.p1 : 0.01f, effect.p2 > 0.f ? effect.p2 : 3.f,
                                             effect.p3 > 0.f ? effect.p3 : 1.f});
            break;
        }
    }
    return attached;
}

void BulletColor(int weaponId, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
    static const uint8_t kPalette[20][3] = {
        {255, 45, 45},  {200, 20, 90},  {255, 140, 20},  {255, 230, 30},  {255, 80, 0},
        {150, 235, 40}, {30, 220, 220}, {160, 70, 240},  {255, 120, 200}, {235, 40, 220},
        {70, 170, 255}, {200, 150, 80}, {235, 235, 245}, {30, 220, 150},  {150, 100, 255},
        {100, 40, 180}, {255, 195, 30}, {150, 150, 160}, {40, 120, 255},  {120, 240, 30},
    };
    int base = weaponId;
    bool ult = false;
    if (base >= 20 && base < 40) {
        base -= 20;
        ult = true;
    }
    if (base < 0 || base >= 20) {
        r = 255;
        g = 255;
        b = 100;
        a = 230;
        return;
    }
    r = kPalette[base][0];
    g = kPalette[base][1];
    b = kPalette[base][2];
    if (ult) {
        a = 255;
    } else {
        r = static_cast<uint8_t>(r + (255 - r) * 0.5f);
        g = static_cast<uint8_t>(g + (255 - g) * 0.5f);
        b = static_cast<uint8_t>(b + (255 - b) * 0.5f);
        a = 220;
    }
}

// Map a weapon id to its dedicated bullet sprite slot. Normal weapons 0-7 map to
// Bullet0-7, ultimates 20-27 to BulletU0-7. Anything else uses the generic
// Bullet. The renderer falls back to the generic sprite if the specific file is
// absent, so this is safe to return even before the art exists.
uint8_t BulletSpriteFor(int weaponId) {
    if (weaponId >= 0 && weaponId < kWeaponFamilyCount)
        return static_cast<uint8_t>(SpriteType::Bullet0) + static_cast<uint8_t>(weaponId);
    if (IsUltimateWeaponId(weaponId))
        return static_cast<uint8_t>(SpriteType::BulletU0) + static_cast<uint8_t>(weaponId - kUltimateIdOffset);
    return static_cast<uint8_t>(SpriteType::Bullet);
}
} // namespace

void ResetBulletFactoryState(uint64_t seed) {
    s_factoryRng = seed ? seed : 0xB17E5F00D1234567ULL;
}

void SpawnPlayerBullet(float px, float py, float vx, float vy, const WeaponDef& def, int linkGroup,
                       float weaponFamilyDamageMult, bool fromOnKill) {
    auto bullet = gPoolManager.acquire(PoolType::Bullet);
    if (!bullet.is_valid())
        return;

    uint8_t cr, cg, cb, ca;
    BulletColor(def.id, cr, cg, cb, ca);
    // If a dedicated bullet sprite is present its color is already baked in, so
    // render with a white tint to show the art as-authored. Only the generic
    // fallback sprite gets the per-weapon tint.
    const uint8_t spr = BulletSpriteFor(def.id);
    if (IsSpriteLoaded(static_cast<SpriteType>(spr))) {
        cr = cg = cb = 255;
        ca = 255;
    }
    const float damage = def.damage * gTechTreeBonuses.allDamageMult * weaponFamilyDamageMult;

    bullet.add<ActiveTag>()
        .set<TransformComponent>({px, py})
        .set<VelocityComponent>({vx, vy})
        .set<HitboxComponent>({def.bulletSize})
        .set<BulletComponent>({damage, def.bulletLifetime, def.bulletSpeed, def.id, linkGroup, def.acceptsBulletMods,
                               def.acceptsBulletMods && !fromOnKill})
        .set<RenderComponent>({def.bulletSize, cr, cg, cb, ca})
        .set<SpriteComponent>({spr});

    AttachedEffects attached = AttachEffects(bullet, def);
    // The roll comes first so the factory RNG advances for bombs and ricochets as before.
    if (def.acceptsBulletMods && RollPierceProc() && !attached.refusesPierceProc)
        attached.pierce = std::min(std::max(attached.pierce, 1) + 1, PierceData::kMaxTracked);
    if (attached.pierce > 0)
        bullet.set<PierceData>({attached.pierce});

    // Apply global tech tree crit bonuses
    if (gTechTreeBonuses.critChanceAdd > 0.f || gTechTreeBonuses.critDamageAdd > 0.f) {
        // Weapons without native CriticalHitData inherit the game's default crit
        // multiplier (data/bullet_effects.json), not a hardcoded 2.0x that would
        // let them out-crit the dedicated crit weapon (short_gun, 1.5x).
        if (!attached.hasCrit)
            attached.crit = {0.f, gDataRegistry.getBulletEffectDefaults().critMultiplier};
        attached.crit.chance += gTechTreeBonuses.critChanceAdd;
        attached.crit.multiplier += gTechTreeBonuses.critDamageAdd;
        attached.hasCrit = true;
    }
    if (attached.hasCrit)
        bullet.set<CriticalHitData>(attached.crit);
}

void FireWeaponOnKillBurst(float x, float y, const WeaponDef& def, uint64_t& rng, float weaponFamilyDamageMult) {
    const auto& ac = gDataRegistry.getAudioConfig();
    EmitAudioEvent(SoundID::kSeedFire, ac.onKillShotVolume, x, y, static_cast<uint8_t>(ac.onKillShotPriority));
    for (int i = 0; i < def.bulletCount; ++i) {
        const float a = (randF(rng) - 0.5f) * def.spreadAngle;
        SpawnPlayerBullet(x, y, std::cos(a) * def.bulletSpeed, std::sin(a) * def.bulletSpeed, def, 0,
                          weaponFamilyDamageMult, /*fromOnKill=*/true);
    }
}
