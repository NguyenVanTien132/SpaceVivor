#pragma once
#include "components/upgrades.hpp"

#include <cstddef>
#include <cstdint>

enum class PlayerShipId : std::uint8_t;

// Run-local bonuses derived from PlayerUpgrades::stacks[].
// Recomputed after each card pick (RecomputeUpgradeBonuses).
// Reset to defaults at the start of every new run (ResetUpgradeBonuses).
// Per-stack strengths come from data/upgrades.json (UpgradeTuningData); the
// formulas are noted below without literals so they cannot drift from the data.
struct UpgradeBonuses {
    // Pre-computed multipliers read per-frame by systems.
    float allDamageMult = 1.f;       // AllDMG:      1 + perStack * stacks
    float allCDRMult = 1.f;          // AllCDR:      max(floor, 1 - perStack * stacks)
    float xpMult = 1.f;              // XPAmplifier: 1 + perStack * stacks
    float ghostFormRadiusMult = 1.f; // GhostForm:   max(floor, 1 - perStack * stacks)
    float dashCDRMult = 1.f;         // DashCDR:     max(floor, 1 - perStack * stacks)
    float dashDurationMult = 1.f;    // DashDuration:1 + perStack * stacks
    float hpDropRateMult = 1.f;      // MedDropBoost:(1/base)^stacks on wait time

    // Stack counts for at-damage-time conditionals (checked in BulletHitSystem).
    int rageCoreStacks = 0;      // RageCore:      bonus dmg below an HP threshold
    int weaponSynergyStacks = 0; // WeaponSynergy: bonus dmg per weapon held

    // Bullet-behaviour cards. The chance cards add to the chance a ship passive
    // already provides (see VolleyChance / PierceChance / BlastChance).
    float cardVolleyChance = 0.f; // TwinVolley:     perStack * stacks
    float cardPierceChance = 0.f; // PiercingRounds: perStack * stacks
    float cardBlastChance = 0.f;  // BlastRounds:    perStack * stacks
    int pointBlankStacks = 0;     // PointBlank: bonus damage near the ship
    int frostStacks = 0;          // FrostRounds: slow applied by each hit

    // Revive: survive one fatal hit per run.
    bool reviveAvailable = false; // true when Revive card is held
    bool reviveConsumed = false;  // set true after first trigger; cleared by reset
};

extern UpgradeBonuses gUpgradeBonuses;

inline bool IsReviveReady() {
    return gUpgradeBonuses.reviveAvailable && !gUpgradeBonuses.reviveConsumed;
}

// Shared player state written by CombatSystem, read by BulletHitSystem.
// Both run in PhaseCombat; CombatSystem registers first so write-before-read
// within the same frame is guaranteed.
extern float gPlayerHPFrac; // current / max HP (RageCore gate)
extern float gPlayerX;      // ship position (PointBlank range gate)
extern float gPlayerY;
extern int gPlayerWeaponCount; // logical weapon cards (Ultimate counts as three)

void RecomputeUpgradeBonuses(const PlayerUpgrades& upgrades);

// Ship passive. The flown ship raises one of the three bullet chances above; the
// chance cards add to it. Written every frame by CombatSystem from the player's
// PlayerShipSelection so it follows menu changes and run resets automatically.
void SetActiveShipPassive(PlayerShipId id);
void FormatShipPassiveDesc(PlayerShipId id, char* out, size_t outSize);

// Effective bullet chances (ship passive + cards), clamped to [0, 1].
float VolleyChance(); // extra bullet per volley
float PierceChance(); // bullet pierces one more target
float BlastChance();  // hit detonates a small blast

// PointBlank damage multiplier for a target whose edge is edgeDistance from the ship.
float PointBlankDamageMult(float edgeDistance);

// FrostRounds speed multiplier applied to a hit target (1 = no slow).
float FrostSlowMultiplier();
void ResetUpgradeBonuses();

// Maximum stack count that can still change gameplay. Reduction upgrades derive
// this from their per-stack value and floor in upgrades.json; uncapped upgrades
// retain the storage limit of PlayerUpgrades.
int EffectiveUpgradeStackCap(UpgradeID id);
bool CanAddUpgradeStack(UpgradeID id, const PlayerUpgrades& upgrades);

// Aggregate in-run damage multiplier from the upgrade cards, applied to EVERY
// enemy-damage event so the direct-hit and AOE paths stay identical:
//   AllDMG * RageCore (only below the HP threshold) * WeaponSynergy (per weapon).
// Reads gUpgradeBonuses plus the per-frame gPlayerHPFrac / gPlayerWeaponCount,
// and the tuning values from data/upgrades.json.
float ComputeUpgradeDmgMult();

// Player-facing description of an upgrade card, rendered from the same tuning
// values the code applies, so the text can never drift from the numbers.
void FormatUpgradeDesc(UpgradeID id, char* out, size_t outSize);

// Effective player hitbox radius after GhostForm upgrade shrink.
// Used by combat_system and boss_ability_system to stay in sync.
inline float EffectivePlayerHitboxRadius(float baseRadius) {
    return baseRadius * gUpgradeBonuses.ghostFormRadiusMult;
}
