#pragma once

#include <cstdint>
#include <string>
#include <cmath>

enum class AIMovementType : uint8_t {
    DirectSeek = 0,     // Mimic
    Pursuit = 1,        // Beta, Boss
    OffsetFlanking = 2, // Gamma
    StateMachine = 3,   // Hollow
};

// Converts movement_type JSON string to enum.
inline AIMovementType parseMovementType(const std::string& s) {
    if (s == "pursuit")
        return AIMovementType::Pursuit;
    if (s == "offset_flanking")
        return AIMovementType::OffsetFlanking;
    if (s == "state_machine")
        return AIMovementType::StateMachine;
    return AIMovementType::DirectSeek;
}

struct PlayerStats {
    float speed = 200.f; // overwritten from balance_config.json at startup
    float magnetRadius = 192.f;
    float acceleration = 10.f;
    float drag = 3.f;
};

struct DashState {
    float dashSpeed = 600.f; // matches balance_config.json dash_speed
    float dashDuration = 1.2f;
    float dashCooldown = 8.f;
    float iframeDuration = 1.5f;
    float dashTimer = 0.f;
    float iframeTimer = 0.f;
    float cooldownTimer = 0.f;
    float lastDirX = 0.f;
    float lastDirY = -1.f;
    bool isActive = false;
    bool iframeActive = false;
    // Dash cleanses debuffs and blocks new ones for the whole dash plus this
    // grace, so a sonic wave still passing over the ship cannot re-slow it.
    float debuffGraceSeconds = 0.4f;
    float debuffGraceTimer = 0.f;
    bool disabled = false; // boss aura can temporarily disable dash
};

struct MagnetState {
    float radius = 192.f;
    bool active = true;
};

struct AIState {
    // Spawn-time config copied from EnemyData.
    AIMovementType movementType = AIMovementType::DirectSeek;
    float speed = 20.f;
    float maxForce = 250.f;       // Reynolds steering cap (px/s^2); applied as maxForce*dt per frame
    float dashSpeed = 20.f;       // Hollow
    float normalMaxForce = 250.f; // Hollow
    float dashMaxForce = 250.f;   // Hollow
    float attackRange = 80.f;     // Gamma
    float flankOffset = 120.f;    // Gamma
    float phase0Dur = 3.0f;       // Hollow
    float phase1Dur = 0.4f;       // Hollow
    float phase2Dur = 0.417f;     // matches enemies.json phase2_duration   // Hollow

    // Runtime state
    int phase = 0;       // Hollow
    float timer = 0.f;   // Phase countdown
    float targetX = 0.f; // Hollow
    float targetY = 0.f; // Hollow

    // Ranged attack config (copied from EnemyData at spawn; fireCooldown 0 = disabled)
    float fireCooldown = 0.f;
    float fireBulletSpeed = 170.f;
    float fireBulletDamage = 40.f;
    float fireBulletLifetime = 3.f;
    float fireBulletRadius = 4.f;
    float fireTelegraphTime = 0.3f;
    // Ranged attack runtime state
    float fireTimer = 0.f;      // counts down to next telegraph
    float telegraphTimer = 0.f; // >0 while telegraphing (white flash)
    // A freshly spawned shooter fires once at its first active tick: no wind-up, no telegraph,
    // no range check. Set by the director only, so mutation-granted shooters never get it.
    bool openingShotPending = false;
    // Actual selected ranged target, also used to orient artillery artwork.
    float rangedAimX = 0.f;
    float rangedAimY = -1.f;
};

// Runtime mutations granted by a boss's mutation field.
// Hollow and Gamma spawn with their native dash/ranged effect already set.
struct EnemyMutationState {
    bool hasDash = false;
    bool hasRanged = false;
    bool grantedRanged = false; // shooter created by a mutation, not native Gamma
    int statStacks = 0;
    int appliedMutations = 0;

    // Captured on the first stat mutation so repeated upgrades are additive
    // and do not compound from already-scaled values.
    bool statsCaptured = false;
    float baseHpMax = 0.f;
    float baseSpeed = 0.f;
    float baseMaxForce = 0.f;
    float baseNormalMaxForce = 0.f;
    float baseDashSpeed = 0.f;
    float baseDashMaxForce = 0.f;
    float baseHitboxRadius = 0.f;
};

struct GemData {
    int tier = 1;
    float experience = 1.f;
    float lifetime = 30.f;
};

// Per-enemy gem drop weights (T1/T2/T3), copied from EnemyData at spawn.
struct GemDropWeights {
    float w1 = 100.f, w2 = 0.f, w3 = 0.f;
};

struct GameStats {
    float xp = 0.f;
    int gemsCollected = 0;
    int killCount = 0;
    int bossKills = 0;
    float survivalTime = 0.f;
    int energyCrystals = 0; // in-match EC pool loaded from meta at start
    int dashCount = 0;
    double bulletDamage = 0.0; // double: float loses precision above ~1e7 cumulative damage
    double totalDamage = 0.0;
    int upgradeCount = 0;
};

// Result screen state shown when the player dies; persists until dismissed.
struct ResultScreenState {
    bool active = false;
    bool restartRequested = false;  // R key pressed
    bool mainMenuRequested = false; // M key pressed
    bool triggered = false;         // death latch: snapshot fired once per run (survives dismiss)
    bool transitionStarted = false; // fade-to-black has begun
    float postDeathTimer = 0.f;     // time elapsed since the lethal hit
};

// Snapshot of final stats, copied from GameStats on player death; survives GameStats reset.
struct ResultSnapshot {
    int kills = 0;
    int bossKills = 0;
    int gems = 0;
    int energyCrystals = 0; // EC remaining at death
    float survivalTime = 0.f;
    int threatLevel = 0;
    int upgrades = 0;
    int dashes = 0;
    double bulletDamage = 0.0;
    double totalDamage = 0.0;
    int earnedEC = 0;           // EC from survival formula (saved while the result screen is active)
    bool rewardApplied = false; // guard: applied exactly once after a successful save
};

struct WeaponInstance {
    int defId = -1;            // WeaponDef id, the DataRegistry lookup key; -1 means empty slot
    float cooldownTimer = 0.f; // counts down to zero, then fires
    int stackCount = 1;        // copies held; 3 copies merge into the ultimate
    bool isUltimate = false;
};

// Max weapon slots; used as an array size so it must stay constexpr.
constexpr int kMaxWeaponSlots = 24;
constexpr int kTrackedWeaponFamilies = 20;

struct PlayerWeapons {
    WeaponInstance slots[kMaxWeaponSlots] = {};
    int count = 0;
    // Once every physical slot is occupied, another pickup compounds +5%
    // damage for that base weapon family instead of changing the slot layout.
    uint16_t overflowDamageStacks[kTrackedWeaponFamilies] = {};
};

// Health pickup data carrying the configured heal amount per entity.
struct HealthPickupData {
    float healAmount = 75.f; // HP restored on collection
};

// Countdown on a floor pickup (health kit, magnet); the pickup is released
// when it reaches zero. Absent on pickups configured to never expire.
struct PickupLifetime {
    float remaining = 0.f;
};

// Weapon pickup dropped by a boss on death.
// Three entities are spawned as a group; picking one despawns the other two.
struct WeaponPickupData {
    int defId = -1;         // weapon definition ID to give on collection
    float lifetime = 120.f; // remaining seconds before auto-despawn
    int groupId = -1;       // links the entities from the same boss death
};

inline float calcUpgradeThresholdPower(int level, float base, float exponent) {
    if (level < 1)
        return 1.f;
    return base * std::pow(static_cast<float>(level), exponent);
}

// One card slot in the Contextual HUD batch (cards shown at a time)
struct UpgradeHUDCard {
    int id = -1;         // upgrade card ID; -1 means empty slot
    char name[48] = {};  // display name
    char desc[128] = {}; // short description
    int stackOwned = 0;  // copies player already owns
};

// Per-player contextual upgrade HUD state machine.
struct UpgradeHUDState {
    // XP threshold tracking is cumulative; GameStats.xp never resets.
    int upgradeStep = 0;         // upgrades triggered so far; next threshold uses n = upgradeStep + 1
    float nextThresholdXP = 0.f; // cumulative XP target for the next HUD trigger (init = TH(1))

    // HUD batch queue: pendingBatches > 0 means more batches are waiting.
    int pendingBatches = 0;

    // Delay timer before opening HUD: wait 1.5s after collecting gems before displaying cards
    float delayTimer = 0.f;
    // Grace period after collecting a health, magnet, or weapon pickup.
    float pickupSuppressTimer = 0.f;

    // HUD display state
    bool active = false;
    int focusIdx = 0;         // focused card index
    float timeoutTimer = 0.f; // s elapsed since HUD opened; auto-close at kHUDTimeout
    int clickedCardIdx = -1;  // UI click request, consumed by ContextualHUDSystem

    // The cards for the current batch
    UpgradeHUDCard cards[3];
};

// Weapon pickup spawn queue. Only one batch of three weapon pickups can be on
// the map at a time; additional boss drops queue until the active batch resolves.
struct WeaponQueueState {
    int pendingBatches = 0;
    int activeGroupId = -1; // active pickup group; -1 means none
};
