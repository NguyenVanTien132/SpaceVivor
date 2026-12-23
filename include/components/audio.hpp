#pragma once
#include <cstdint>
#include <unordered_map>
#include <vector>
#include "raylib.h"

// Audio engine components.

using SoundId = uint32_t;

// Compile-time FNV-1a hash that avoids runtime string lookups.
constexpr uint32_t fnv1a(const char* s, uint32_t h = 2166136261u) {
    return *s ? fnv1a(s + 1, (h ^ static_cast<uint8_t>(*s)) * 16777619u) : h;
}

// Named sound IDs computed at compile time from canonical string names.
namespace SoundID {
constexpr SoundId kBulletFire = fnv1a("bullet_fire");
constexpr SoundId kBulletImpact = fnv1a("bullet_impact");
constexpr SoundId kEnemyDeath = fnv1a("enemy_death");
constexpr SoundId kPlayerHit = fnv1a("player_hit");
constexpr SoundId kGemPickup = fnv1a("gem_pickup");
constexpr SoundId kLevelUp = fnv1a("level_up");
constexpr SoundId kUiClick = fnv1a("ui_click");
constexpr SoundId kBossRoar = fnv1a("boss_roar");
constexpr SoundId kBossDeath = fnv1a("boss_death");
constexpr SoundId kScatterFire = fnv1a("scatter_fire");
constexpr SoundId kPierceFire = fnv1a("pierce_fire");
constexpr SoundId kBombFire = fnv1a("bomb_fire");
constexpr SoundId kSeedFire = fnv1a("seed_fire");
constexpr SoundId kRicochetFire = fnv1a("ricochet_fire");
constexpr SoundId kDecoyFire = fnv1a("decoy_fire");
constexpr SoundId kCriticalHit = fnv1a("critical_hit");
constexpr SoundId kRicochetHit = fnv1a("ricochet_hit");
constexpr SoundId kExplosion = fnv1a("explosion");
constexpr SoundId kBetaDeath = fnv1a("beta_death");
constexpr SoundId kGammaDeath = fnv1a("gamma_death");
constexpr SoundId kHollowDeath = fnv1a("hollow_death");
constexpr SoundId kEnemyFire = fnv1a("enemy_fire");
constexpr SoundId kEnemyWarning = fnv1a("enemy_warning");
constexpr SoundId kHollowDash = fnv1a("hollow_dash");
constexpr SoundId kDash = fnv1a("dash");
constexpr SoundId kPlayerDeath = fnv1a("player_death");
constexpr SoundId kHealthPickup = fnv1a("health_pickup");
constexpr SoundId kMagnetPickup = fnv1a("magnet_pickup");
constexpr SoundId kWeaponPickup = fnv1a("weapon_pickup");
constexpr SoundId kUiHover = fnv1a("ui_hover");
constexpr SoundId kUiBack = fnv1a("ui_back");
constexpr SoundId kPause = fnv1a("pause");
constexpr SoundId kResume = fnv1a("resume");
constexpr SoundId kBossWarning = fnv1a("boss_warning");
constexpr SoundId kBossCharge = fnv1a("boss_charge");
constexpr SoundId kBossSpray = fnv1a("boss_spray");
constexpr SoundId kBossSummon = fnv1a("boss_summon");
constexpr SoundId kBossCorruption = fnv1a("boss_corruption");
constexpr SoundId kCollectorSpawn = fnv1a("collector_spawn");
constexpr SoundId kCollectorDeath = fnv1a("collector_death");
constexpr SoundId kMineWarning = fnv1a("mine_warning");
constexpr SoundId kBlackholeWarning = fnv1a("blackhole_warning");
constexpr SoundId kBlackholeBurst = fnv1a("blackhole_burst");
constexpr SoundId kBlackholeFire = fnv1a("blackhole_fire");
constexpr SoundId kOverclock = fnv1a("overclock");
constexpr SoundId kTimeFreeze = fnv1a("time_freeze");
constexpr SoundId kSuppression = fnv1a("suppression");

} // namespace SoundID

inline SoundId WeaponSoundForFamily(int id) {
    switch (id >= 20 ? id - 20 : id) {
    case 1:
        return SoundID::kScatterFire;
    case 2:
        return SoundID::kPierceFire;
    case 3:
        return SoundID::kBombFire;
    case 4:
        return SoundID::kSeedFire;
    case 5:
        return SoundID::kRicochetFire;
    case 6:
        return SoundID::kDecoyFire;
    case 7:
        return SoundID::kBlackholeFire;
    default:
        return SoundID::kBulletFire;
    }
}

// Fire-and-forget sound event queued for playback.
// Gameplay systems emit these events; AudioProcessSystem handles playback.
struct AudioEvent {
    SoundId soundId = 0;
    float volume = 1.f;
    float pitch = 1.f;
    uint8_t priority = 128; // 0 = highest importance, 255 = lowest
    float posX = 0.f;       // world position for distance culling
    float posY = 0.f;
};
