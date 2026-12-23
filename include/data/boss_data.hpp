#pragma once

// Boss ability config (boss_abilities.json).

// Boss abilities config.
// Defaults mirror boss_abilities.json so a missing key falls back to the shipped value.
struct BossAbilitiesConfigData {
    float bulletSprayCooldown = 2.5f;
    int bulletSprayCount = 8;
    float bulletSpraySpeed = 250.f;
    float bulletSprayDamage = 40.f; // fixed: never scaled by threat level
    float bulletSprayLifetime = 2.5f;
    float bulletSprayRadius = 8.f;
    // Spray is aimed at the target: one fan, or (from unlockSprayPincer) sometimes two
    // narrower fans leaving a gap on the aim line.
    float bulletSprayFanDegrees = 40.f; // total arc at threat 1, widened to scalingSprayFanDegreesMax
    float sprayPincerOffsetDegrees = 32.f; // centre of each pincer fan, measured from the aim line
    int unlockSprayPincer = 6;
    float sprayPincerChance = 0.5f; // chance that an unlocked spray comes as two fans
    // Special spray bullets. Each bullet rolls once its kind is unlocked; they deal the
    // normal spray damage. A kind's chance rises linearly from `chance` at its unlock level to
    // `chanceMax` at scalingThreatLevelEnd.
    int unlockSlowBullet = 6;
    float slowBulletChance = 0.2f;
    float slowBulletChanceMax = 0.4f;
    float slowBulletSeconds = 3.f;
    float slowBulletFraction = 0.5f; // cooldown-tick slow on weapons, dash and the active ability
    // Split: breaks into two children only when its lifetime ends.
    int unlockSplitBullet = 10;
    float splitBulletChance = 0.1f;
    float splitBulletChanceMax = 0.2f;
    float splitDamageMult = 0.5f;       // child damage vs the parent
    float splitChildLifetime = 1.5f;
    float splitChildRadiusMult = 0.7f;
    float splitSpreadMin = 0.7f; // child heading = parent heading + or - perpendicular * k, k in [min, max]
    float splitSpreadMax = 1.4f;
    // Accelerating: leaves at startSpeedMult of the spray speed and eases up to endSpeedMult.
    int unlockAccelBullet = 10;
    float accelBulletChance = 0.1f;
    float accelBulletChanceMax = 0.2f;
    float accelStartSpeedMult = 0.35f;
    float accelEndSpeedMult = 1.8f;
    float accelSeconds = 1.5f;

    float chargeCooldown = 6.f;
    float chargeWarningTime = 0.8f;
    float chargeWarningFloor = 0.65f; // the telegraph never lasts less than this, whatever the scaling
    float chargeSpeed = 600.f;
    float chargeDuration = 0.6f;
    float chargeTurnRate = 1.5f; // rad/s the dash heading may rotate toward the target
    float chargeDamage = 35.f;
    float summonCooldown = 10.f;
    int summonCount = 9;
    float summonConeHalfAngle = 0.85f; // radians; minions fan out this far to each side of the aim line

    // Skill unlock thresholds (boss threat level). A boss draws its loadout
    // from the skills whose threshold it has reached.
    int unlockCharge = 1;
    int unlockSpray = 4;
    int unlockSummon = 6;
    int unlockMutationField = 8;
    int unlockMineRing = 10;
    int unlockNoise = 12;
    // Number of skills a boss carries: 1 until the second/third slot levels.
    int loadoutSecondSlotLevel = 4;
    int loadoutThirdSlotLevel = 8;
    // Minimum seconds between two cast skills (charge, spray, summon, mine ring).
    float castGapSeconds = 1.5f;

    // Mine ring: cast once, when the boss first drops to triggerHpFraction of its max HP.
    // Two closed rings of sensor mines are laid just outside the camera around the player, so
    // the player cannot run one way forever. Higher threat packs the mines closer together
    // (spacing factor moves to the Min value by scalingThreatLevelEnd); the rings' size and the
    // mines' own stats never change. Boss mines have their own cap, separate from Bomber mines.
    int mineRingRings = 2;
    float mineRingTriggerHpFraction = 0.7f;
    float mineRingMargin = 140.f;
    float mineRingGap = 380.f;
    float mineRingSpacingFactor = 0.92f;
    float mineRingSpacingFactorMin = 0.65f;
    float mineRingSensorRadius = 190.f;
    float mineRingLifetime = 25.f;
    float mineRingArming = 0.6f;
    float mineRingRetrySeconds = 2.f; // wait before retrying when the boss mine cap is full

    // Noise: drifting fog (see systems/screen_noise.hpp). Each knob has a base value and a value at max
    // threat; the boss's threat level blends between them.
    float noiseBlendSeconds = 1.5f;
    float noiseDecaySeconds = 6.f;
    int noiseCloudCount = 5;
    int noiseCloudCountMax = 20;
    float noiseDiameterMin = 320.f; // px
    float noiseDiameterMax = 480.f;
    float noiseDiameterMaxAtMaxThreat = 960.f;
    float noiseSpeed = 22.f; // px/s
    float noiseSpeedMax = 60.f;
    float noiseAlpha = 0.45f; // opacity of a cloud's core band at the top of its breath
    float noiseAlphaMax = 0.8f;
    float noiseLifeMin = 7.f;
    float noiseLifeMax = 13.f;
    float noiseSafeCoverage = 0.4f; // cap on the fog opacity around the view centre
    float noiseSafeRadius = 150.f;

    // Mutation field: while a boss that carries the
    // skill is alive, regular enemies spawned by the director may mutate.
    float mutationChanceBase = 0.45f;          // at boss spawn, threat 1
    float mutationChanceBaseMax = 0.75f;       // at scalingThreatLevelEnd
    float mutationChanceRampPerSecond = 0.01f; // added per second the boss stays alive
    float mutationChanceMax = 1.f;
    int mutationMaxConcurrentRanged = 12; // active shooters granted by the field
    int mutationRangedMinThreat = 6;      // Ranged is unavailable below this level
    float mutationDashWeight = 1.f;
    float mutationRangedWeight = 1.f;
    float mutationStatsWeight = 1.f;
    float mutationHpBonusPerStack = 0.20f;
    float mutationSpeedBonusPerStack = 0.10f;
    float mutationHitboxBonusPerStack = 0.05f;

    // Summoned minion parameters (relative to base "beta" archetype).
    float minionSpeedMult = 1.5f;   // speed multiplier vs base archetype speed
    float minionHpMult = 1.5f;      // HP multiplier vs base archetype HP
    float swarmSpawnRadius = 100.f; // distance from boss center at which minions spawn (px)

    // Per-threat-level ability scaling (applied at boss spawn)
    float scalingCooldownMultPerLevel = 0.01f;
    float scalingCooldownMultFloor = 0.5f;
    int scalingThreatLevelEnd = 24;
    int scalingSprayCountMax = 20;
    float scalingSprayFanDegreesMax = 80.f;
    float scalingSprayLifetimeMax = 4.f;
    float scalingChargeWarningMin = 0.5f;
    float scalingChargeDurationMax = 0.8f;
    float scalingDamageMultPerLevel = 0.02f;
    float scalingDamageMultCap = 2.5f;
    float scalingSwarmCountPerLevel = 0.40f;
    int scalingSwarmCountMax = 18;
    // Fractions reached at scalingThreatLevelEnd: shorter gap between casts, faster spray, faster charge.
    float scalingCastGapReduction = 0.4f;
    float scalingSpraySpeedBonus = 0.3f;
    float scalingChargeSpeedBonus = 0.25f;
};
