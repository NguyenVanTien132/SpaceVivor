#pragma once

#include <array>
#include <cstdint>

// Optional multiplier applied only to regular enemy contact damage. The
// absence of this component preserves the current contact-damage formula.
struct ContactDamageScale {
    float multiplier = 1.f;
};

struct HazardTag {};

// How long each one-shot hazard effect plays. The simulation starts the countdown from
// these and the renderer divides by them for the animation progress, so both must agree.
constexpr float kAsteroidBreakSeconds = .36f;
constexpr float kBlackHoleBlastSeconds = .42f;
constexpr float kMineBlastSeconds = .38f; // mines of both owners and the Bomber's bomb

enum class HazardOwner : uint8_t {
    Environment = 0,
    Boss = 1,
    Player = 2,
    Enemy = 3, // laid by a regular enemy (Bomber)
};

enum class BlackHolePhase : uint8_t {
    Growing = 0,
    Warning = 1,
    Exploded = 2,
};

// Added only when a lethal hit establishes its source. Missing attribution
// deliberately keeps the existing player-owned reward and kill behavior.
struct HazardKillOutcome {
    bool grantsPlayerStats = true;
    bool grantsDeathRewards = true;
    bool triggersOnKillWeapons = true;
    int gemDropMultiplier = 1; // the kill drops this many gems instead of one
};

// Slow is applied after controller/AI velocity writes. The motion restore
// system removes only the previous frame's slowdown before those writers run.
struct HazardMotionState {
    float actualVx = 0.f;
    float actualVy = 0.f;
    float slowInputVx = 0.f;
    float slowInputVy = 0.f;
    float slowOutputVx = 0.f;
    float slowOutputVy = 0.f;
    float appliedForceVx = 0.f;
    float appliedForceVy = 0.f;
    float appliedSlowMultiplier = 1.f;
    bool hasAppliedSlow = false;
    bool hasActualVelocity = false;
};

// Added only to normally-stationary pickups while a black hole pulls them.
// Once the field ends, the temporary velocity is damped back to rest and the
// component is removed so the pickup returns to its ordinary static behavior.
struct HazardPickupDrift {};

struct HazardSlowEffect {
    float remainingSeconds = 0.f;
    float multiplier = 1.f;
};

// Toxic trail and boss Slow-bullet debuff: weapon, dash and ship-skill cooldowns tick
// (1 - slowFraction) as fast. Never stacks: re-applying refreshes the timer and keeps the larger.
struct CooldownSlowEffect {
    float remainingSeconds = 0.f;
    float slowFraction = 0.f;
};

// Bounded target history prevents an asteroid from damaging one overlapping
// entity every frame while keeping the pooled component fixed-size.
constexpr int kHazardMaxTrackedTargets = 24;
struct AsteroidHazard {
    uint64_t carrierId = 0;
    uint64_t launchOwner = 0; // ignore owner only until the thrown rock clears its hull
    float lifetime = 20.f;
    float damage = 34.f;
    float targetCooldown = 0.9f;
    std::array<uint64_t, kHazardMaxTrackedTargets> targetIds{};
    std::array<float, kHazardMaxTrackedTargets> targetCooldowns{};
    uint32_t replacementIndex = 0;
    float integrity = 360.f;
    float projectileDamageMultiplier = .10f;
    float breakRemaining = 0.f;
    float impactRemaining = 0.f;
    float impactX = 0.f, impactY = 0.f;
    float impactNormalX = 1.f, impactNormalY = 0.f;
};

struct MineHazard {
    HazardOwner owner = HazardOwner::Boss;
    uint64_t ownerEntityId = 0;
    float lifetimeRemaining = 60.f;
    float armingSeconds = 0.75f;
    float warningSeconds = 0.85f;
    float warningRemaining = 0.f;
    float sensorRadius = 170.f;
    float blastRadius = 118.f;
    float damage = 62.f;
    // Only player mines slow (enemies); hostile mines never slow anything.
    float slowSeconds = 0.f;
    float slowMultiplier = 1.f;
    float effectRemaining = 0.f;
    bool triggered = false;
    bool effectPending = false;
    bool detonated = false;
};

struct BlackHoleHazard {
    BlackHolePhase phase = BlackHolePhase::Growing;
    // Environment holes pull and hurt everything. Player holes (BlackHole Gun)
    // pull only enemies, enemy bullets and gems, and their blast hurts enemies.
    HazardOwner owner = HazardOwner::Environment;
    float perObjectBonus = 0.f; // player holes: blast bonus per object caught
    float maxBonus = 0.f;       // player holes: cap on the total bonus
    float bossPullFactor = 1.f; // player holes: fraction of the pull a boss feels
    float warningSeconds = 1.2f;
    float ageSeconds = 0.f;
    float growthSeconds = 8.f;
    float warningRemaining = 0.f;
    float explosionRemaining = 0.f;
    float initialPullRadius = 140.f;
    float maximumPullRadius = 300.f;
    float maximumPullAcceleration = 3600.f;
    float blastRadius = 178.f;
    float blastDamage = 88.f;
    bool effectPending = false;
    bool ultimate = false; // player hole from the ultimate weapon: drawn with the larger sheet
};

// All run-scoped randomness and ambient spawn cadence belong to the world so
// tests and multiple worlds never share a cached generator or query lifetime.
struct HazardSystemState {
    uint64_t randomState = 0x7A4D9E31C2865B0FULL;
    float asteroidSpawnRemaining = 1.f;
    float blackHoleSpawnRemaining = 46.f;
    // Flecs defers entity activation during system iteration. These per-step
    // reservations keep public ability hooks from exceeding caps in one tick.
    uint32_t asteroidReservationsThisFrame = 0;
    uint32_t bossMineReservationsThisFrame = 0;
    uint32_t enemyMineReservationsThisFrame = 0;
    uint32_t blackHoleReservationsThisFrame = 0;
    uint32_t playerBlackHoleReservationsThisFrame = 0;
};
