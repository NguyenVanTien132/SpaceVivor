#pragma once

#include <cstdint>

// Runtime boss ability state attached when the boss spawns.
struct BossAbilitySet {
    // Threat level captured when a deferred boss is spawned from the debt queue.
    int threatLevel = 0;

    // BulletSpray runtime state.
    float bulletSprayCooldown = 0.f;
    float sprayLifetime = 2.5f;

    // Charge Attack runtime state.
    float chargeCooldown = 5.f;
    float chargeTimer = 0.f;         // used for telegraph warning duration
    float chargeDurationTimer = 0.f; // how long the actual high-speed charge lasts
    float chargeWarningTime = 0.8f;
    float chargeDuration = 0.6f;
    float chargeDirX = 0.f;
    float chargeDirY = 0.f;
    bool isCharging = false;

    // Summon Swarm runtime state.
    float summonCooldown = 10.f;

    // Cast scheduling: only one cast skill starts at a time, with a short gap
    // after each start so overlapping timers never stack unreadable attacks.
    float castGap = 0.f;
    float castGapLimit = 1.5f;

    // Skills this boss carries (its loadout). Resolved once at spawn from the
    // skills unlocked at its threat level; see AssignBossAbilities.
    bool hasSpray = true;
    bool hasCharge = true;
    bool hasSummon = true;
    // Mine ring: closed rings of sensor mines around the player (cast skill).
    bool hasMineRing = false;
    // Cast once, the first time the boss falls to the configured HP fraction.
    // The timer only spaces retries when the boss mine cap is full.
    bool mineRingDone = false;
    float mineRingRetryTimer = 0.f;
    // Mutation field: while this boss is alive, the director may mutate the
    // regular enemies it spawns. Passive, so it is not part of cast scheduling.
    bool hasMutationField = false;
    float mutationChanceBase = 0.45f; // threat-scaled chance at boss spawn
    float mutationChanceRamp = 0.01f; // added per second the boss stays alive
    float mutationChanceMax = 1.f;
    int mutationMaxConcurrentRanged = 12;
    int mutationRangedMinThreat = 6;
    // Noise: while this boss is alive drifting fog clouds cover part of the view
    // (see systems/screen_noise.hpp). Passive, so it is not part of cast scheduling.
    bool hasNoise = false;
    uint8_t loadoutMask = 0; // bit per BossSkill, for UI and tests

    // Per-boss resolved parameters (base config * level scaling * variant buff),
    // computed once in AssignBossAbilities at spawn.
    float sprayCooldownLimit = 2.5f;
    int sprayCount = 8;
    float sprayDamage = 20.f;
    float chargeCooldownLimit = 6.f;
    float chargeDamage = 35.f;
    float summonCooldownLimit = 10.f;
    int summonCount = 9;
    // Absolute HP for each summoned swarm minion, resolved at boss spawn so
    // minions scale with threat level like director-spawned enemies.
    float minionHP = 100.f;
};

// Protects the boss from being burst down faster than scaling.boss_min_kill_seconds
// (environment_dna.json); the spawn director overwrites the default below.
struct BossDamageCapState {
    float windowTimer = 0.f;
    float damageInWindow = 0.f;
    float maxDmgFractionPerSecond = 1.0f / 8.0f; // at most 1/8 of max HP per second
};

// What a spray bullet does besides its damage. Children of a Split bullet are Normal.
enum class SprayBulletKind : uint8_t { Normal, Slow, Split, Accel };

// Component attached to boss-fired spray bullets.
struct SprayBulletData {
    float lifetime = 2.5f; // overwritten from registry at spawn
    float damage = 15.f;   // overwritten from registry at spawn
    SprayBulletKind kind = SprayBulletKind::Normal;
    bool child = false; // a child never splits again
    float age = 0.f;       // seconds in flight, drives the Accel speed curve
    float baseSpeed = 0.f; // cruising speed an Accel bullet eases up to
};
