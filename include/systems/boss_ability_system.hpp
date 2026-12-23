#pragma once

#include "flecs.h"
#include "render/sprite_renderer.hpp" // SpriteType for enemy bullet variants
#include "components/boss_abilities.hpp"
#include "components/gameplay.hpp"
#include "data/data_types.hpp"
#include "systems/enemy_mutation.hpp"
#include "systems/hazard_system.hpp"
#include <cstdint>
#include <vector>

// Boss ability system.

// Register per-tick BulletSpray processing.
void RegisterBossAbilitySystem(flecs::world& world);
void ResetBossAbilitySystemState(uint64_t seed = 0);

// Skills a boss can carry. Cast skills are scheduled one at a time; passive
// skills (MutationField, Noise) stay on for as long as the boss is alive.
enum class BossSkill : uint8_t { Charge, Spray, Summon, MutationField, MineRing, Noise, COUNT };

constexpr uint8_t BossSkillBit(BossSkill skill) {
    return static_cast<uint8_t>(1u << static_cast<unsigned>(skill));
}

// Skills unlocked at a boss threat level, in unlock order.
std::vector<BossSkill> BossSkillPool(int threatLevel, const BossAbilitiesConfigData& cfg);

// How many skills a boss carries at a threat level.
int BossLoadoutSize(int threatLevel, const BossAbilitiesConfigData& cfg);

// Assign the current boss ability set to an already-created Boss entity.
// Must be called immediately after the Boss entity is spawned, before first tick.
// The loadout is drawn from BossSkillPool with a staleness bias, so a skill that
// has been left out of recent bosses becomes more likely to appear.
void AssignBossAbilities(flecs::entity boss, int threatLevel = 1);

// Spawn the shared enemy projectile used by bosses, Gamma, and any future
// ranged archetype. It falls back to the generic Bullet sprite if the texture
// is absent.
// Enemy shots are enlarged (hitbox and sprite together) so they are easy to spot.
inline constexpr float kEnemyBulletScale = 2.25f; // 1.5x the earlier 1.5x hitbox, to match the 1.5x larger orb art
void SpawnEnemyBullet(float x, float y, float dirX, float dirY, float speed, float radius, float lifetime,
                      float damage, uint8_t colorId = 0, SprayBulletKind kind = SprayBulletKind::Normal,
                      bool child = false);

// Sprite variant of an enemy bullet. 0 = Gamma shot, 1 = plain spray, 2 = mutated shooter.
// Each special spray kind has its own art so the player can tell them apart.
inline constexpr uint8_t kBulletVariantSpray = 1;
inline constexpr uint8_t kBulletVariantSlow = 3;
inline constexpr uint8_t kBulletVariantSplit = 4;
inline constexpr uint8_t kBulletVariantAccel = 5;
inline constexpr uint8_t kBulletVariantChild = 6;

// Chance (0..1) that one spray bullet is a given special kind at a threat level.
float SprayKindChance(int threatLevel, int unlockLevel, float base, float max, const BossAbilitiesConfigData& cfg);

// Mine ring layout at a threat level: the two rings keep their size, and the mines pack
// closer together as threat rises. The mines' own stats (sensor, lifetime, arming) never change.
BossMineRingSpec BuildMineRingSpec(int threatLevel, const BossAbilitiesConfigData& cfg);

// Heading of a Split child: the parent heading plus or minus its perpendicular scaled by `spread`
// (vector addition), renormalised. `sign` is +1 or -1; `out` is a unit vector.
void SplitChildDirection(float baseX, float baseY, float spread, float sign, float& outX, float& outY);
