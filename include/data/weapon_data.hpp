#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Weapons and bullet effects (weapons.json, bullet_effects.json).

// Weapon id convention of weapons.json: base weapons use ids 0..kWeaponFamilyCount-1 and
// the ultimate form of base weapon N has id N + kUltimateIdOffset.
constexpr int kWeaponFamilyCount = 8;
constexpr int kUltimateIdOffset = 20;
constexpr bool IsUltimateWeaponId(int id) {
    return id >= kUltimateIdOffset && id < kUltimateIdOffset + kWeaponFamilyCount;
}

// Bullet effect data.
enum class BulletEffectType : uint8_t {
    Pierce = 0,
    Ricochet = 1,
    AOE = 2,
    Decoy = 3,
    CriticalHit = 4,
    // On hit or expiry the bullet opens a short-lived player black hole.
    // p1 = bonus per object caught, p2 = maximum total bonus, p3 = size multiplier.
    BlackHole = 5,
};

// One effect entry in a weapon definition.
struct EffectDef {
    BulletEffectType type = BulletEffectType::Pierce;
    float p1 = 0.f, p2 = 0.f, p3 = 0.f;
};

// Weapon system data.
// Targeting logic determines which direction a weapon aims.
enum class TargetingType : uint8_t {
    Nearest = 0,
    Random = 1,
    LineMax = 2,
    ReverseDir = 3,
    // LineMax, but a boss (large target) within shot range is always aimed at first.
    LineMaxBossFirst = 4,
};

// Weapon rarity tier used for drop weights.
enum class WeaponRarity : uint8_t {
    Common = 0,
    Rare = 1,
    Epic = 2,
};

// Weapon definition loaded from weapons.json, immutable after load.
struct WeaponDef {
    int id = 0;
    std::string key;
    std::string name;
    TargetingType targeting = TargetingType::Nearest;
    float damage = 100.f;
    float cooldown = 1.f;
    float bulletSpeed = 25.f;
    float bulletLifetime = 4.f;
    float bulletSize = 3.f;
    int bulletCount = 1;
    float spreadAngle = 0.f;
    std::vector<EffectDef> effects;
    // weapon ID (not list index) of the next upgrade tier; -1 if no further upgrade exists.
    int ultimateDefId = -1;
    float extraShotChance = 0.f;
    int extraShotCount = 0;
    WeaponRarity rarity = WeaponRarity::Common;
    int unlockCost = 0;
    float onKillShotChance = 0.f;
    std::string projectileGroup = "standard";
    bool onKillOnly = false; // if true, weapon fires ONLY on kill (no cadence fire)
    // false = ship passives and bullet-behaviour cards never touch this weapon's
    // bullets (Decoy and BlackHole bullets are not damage projectiles).
    bool acceptsBulletMods = true;
};

// Bullet effect defaults.
struct BulletEffectDefaultsData {
    float aoeRadius = 30.f;
    float aoeDamageMult = 1.f;
    float decoyAttractRadius = 200.f;
    float critChance = 0.1f;
    float critMultiplier = 1.5f;
    // Ricochet impact blast: fraction of the bounce's hit damage dealt to everything in the blast.
    float ricochetBlastDamageFraction = 0.3f;
    // Player black hole (lengths in unscaled units, scaled by the world size).
    float blackHoleGrowthSeconds = 2.2f;
    float blackHoleWarningSeconds = 0.5f;
    float blackHoleInitialRadius = 90.f;
    float blackHoleMaxRadius = 230.f;
    float blackHoleBlastRadius = 150.f;
    float blackHoleAcceleration = 3000.f;
    float blackHoleBossPullFactor = 0.25f; // bosses resist the pull
};
