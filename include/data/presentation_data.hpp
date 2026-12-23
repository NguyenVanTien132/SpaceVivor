#pragma once

#include <cstdint>

// VFX and audio config (vfx_config.json, audio.json).

// VFX config.
struct VFXConfigData {
    float contactShakeMag = 4.f;
    float contactShakeDur = 0.25f;
    float enemyDeathShakeMag = 2.f;
    float enemyDeathShakeDur = 0.1f;
    float bossDeathShakeMag = 8.f;
    float bossDeathShakeDur = 0.6f;
    float hitStopDuration = 0.1f;
    float heavyKillHitStop = 0.025f;        // freeze when a heavy or mutated enemy dies
    float heavyKillHitStopCooldown = 0.45f; // least time between two of those freezes
    float bossDeathHitStop = 0.055f;
    uint8_t playerDeathR = 255, playerDeathG = 200, playerDeathB = 200;
    float playerDeathShockwaveRadius = 80.f;
    float playerDeathShockwaveLifetime = 0.7f;
    float playerDeathShakeMag = 10.f;
    float playerDeathShakeDur = 0.55f;
    float playerDeathDriftDuration = 1.2f;
    float playerDeathFadeDuration = 0.45f;
    // Pickup glow halo (weapon/health/magnet pickups): pulsing radial gradient.
    float pickupGlowRadiusMult = 2.6f; // glow radius = render size * mult
    uint8_t pickupGlowAlpha = 90;      // peak alpha at the glow center
    float pickupGlowPulseSpeed = 3.f;  // radians/sec of the pulse sine
    float pickupGlowPulseAmp = 0.2f;   // +/- radius fraction of the pulse
    float weaponPickupRadius = 12.f;
    uint8_t weaponPickupR = 255, weaponPickupG = 200, weaponPickupB = 50;
    // Floating damage text.
    float damageTextBaseFont = 16.f;
    float damageTextCritScale = 1.6f;
    float damageTextCritPopDuration = 0.15f;
    uint8_t critTextR = 255, critTextG = 215, critTextB = 0;
    // Level-up feedback.
    float levelUpShakeMag = 3.f;
    float levelUpShakeDur = 0.2f;
    // Damage text velocity randomization
    float damageTextLifetime = 0.7f;
    float damageTextVelocityXRange = 15.f;    // ± x velocity
    float damageTextVelocityYBase = -30.f;    // base upward velocity
    float damageTextVelocityYVariance = 20.f; // additional random upward velocity
    // Player-hit floating text color
    uint8_t playerDmgTextR = 255, playerDmgTextG = 60, playerDmgTextB = 60;
    // Boss charge-hit screen shake
    float bossChargeHitShakeMag = 20.f;
    float bossChargeHitShakeDur = 0.4f;
    // HUD: HP bar color thresholds (ratio of current/max HP)
    float hpMediumThreshold = 0.6f; // above this: green; below: yellow
    float hpLowThreshold = 0.2f;    // below this: red + blink
    float xpBarLerpSpeed = 10.f;    // exp-decay rate for the HUD XP bar fill
};

// Audio config.
struct AudioConfigData {
    int poolSize = 64;
    int maxConcurrentPerSound = 4;
    float duckDuration = 2.5f;
    float duckLevel = 0.70f;
    float maxHearDist = 1200.f;
    float pitchVariation = 0.1f;
    float onKillShotVolume = 0.6f;
    int onKillShotPriority = 160;
};
