#pragma once

#include <cstdint>
#include <string>

// Enemy archetype data (enemies.json).

enum class EnemyMechanic : uint8_t { None, Carrier, Poison, Bomber, Sonic };

// Lengths are player-diameter ratios, speeds use the world's base speed scale.
struct EnemyMechanicTuning {
    EnemyMechanic kind = EnemyMechanic::None;
    float throwRange = 6.f, throwSpeed = 1.6f, windup = .7f, aimLock = .3f;
    float recovery = .8f, throwCooldown = 3.f;
    float carriedSpeedMultiplier = .79f;
    float smallRockDiameter = .75f, largeRockDiameter = 1.6f;
    float largeChance = .1f, largeChancePerLevel = .025f, largeChanceMax = .65f;
    float trailWidth = .75f, trailLifetime = 3.f, trailWarning = .25f;
    float poisonDps = 12.f;
    // Poison: standing in the trail stretches weapon and ship-skill cooldowns by
    // this fraction, ramping min -> max with the threat level (never stacking).
    float poisonCdSlowMin = .10f, poisonCdSlowMax = .30f, poisonCdSlowSeconds = 1.f;
    // Both ramps (poison cooldown slow, sonic strength) finish at this level.
    int scaleEndLevel = 30;
    // Sonic: stops at the camera edge, then fires up to `sonicShots` fan-shaped
    // waves at the player, one per entry of sonicCooldowns (seconds before that
    // shot; the first also waits for the stop). A wave front travels at
    // sonicSpeed * base speed for its lifetime and slows every mobile target it
    // sweeps once, by slow * (1 - (1 - sonicFalloff) * distance / range).
    // Angles are degrees, the stop inset is a fraction of the camera half-size.
    int sonicShots = 3;
    float sonicCooldowns[3] = {1.f, 2.5f, 4.f};
    float sonicHalfAngle = 30.f, sonicSpeed = 1.7f;
    float sonicLifetimeMin = 1.2f, sonicLifetimeMax = 2.f;
    float sonicSlowMin = .2f, sonicSlowMax = .4f, sonicFalloff = .5f, sonicSlowSeconds = 1.5f;
    float sonicEdgeInset = .1f;
    // Simultaneous shooters (ramping to ...Late) and live waves. Waits, not skips.
    int sonicMaxActive = 2, sonicMaxActiveLate = 3, sonicWaveCap = 3;
    // Bomber: lays one mine, winds up (windup) and lunges at the player, then
    // detonates on contact or when the lunge ends. Lengths are diameters, the
    // lunge speed is a multiple of the base speed.
    float fuse = .12f, blastRadius = 2.f, blastDamage = 60.f;
    float lungeRange = 4.f, lungeSpeed = 2.f, lungeDuration = .55f, mineRange = 7.f;
    // Killed before it detonates: a short, smaller blast on the spot.
    float deathFuse = .15f, deathRadiusMult = .6f, deathDamageMult = .6f;
};

// Enemy archetype data loaded from enemies.json.
struct EnemyData {
    std::string id;
    float size = 8.f;
    float hitboxRadius = 8.f;
    float hp = 80.f;
    // Share of the threat-level HP growth this archetype receives (0 = never
    // grows, 1 = the full multiplier). Fodder keeps a low share so it stays
    // one- or two-shot at every level instead of turning into a tank.
    float hpScale = 1.f;
    float speed = 20.f;
    std::string movementType = "direct_seek";
    float turnRate = 0.15f;
    float turnRateNormal = 0.15f; // Hollow
    // Gamma
    float attackRange = 80.f;
    float flankOffset = 120.f;
    float flankSpeedRampDistance = 50.f; // Gamma: ramp speed toward this dist from flank point
    // Hollow
    float phase0Dur = 3.0f;
    float phase1Dur = 0.4f;
    float phase2Dur = 2.0f;
    float dashSpeed = 0.f;
    float phase0ApproachSpeedMult = 0.3f;  // Hollow phase-0 speed fraction of ai.speed
    float phase1FrictionDecay = 20.f;      // Hollow phase-1 exponential friction constant
    float phase1InterceptLookahead = 0.2f; // Hollow phase-1 velocity lookahead seconds
    // Boss-specific, interpolated between easy/hard by threat level
    float easySize = 20.f;
    float hardSize = 80.f;
    float easySpeed = 16.f;
    float hardSpeed = 16.f;
    int unlockLevel = 1;
    float baseWeight = 1.f;
    float weightDecay = 1.f;
    int spawnCost = 1;
    float gemWeights[3] = {100.f, 0.f, 0.f}; // T1/T2/T3 gem drop weights (default: T1 only)

    // Presentation. These were if-chains keyed on the archetype id in
    // spawn_director.cpp, which meant adding an archetype required editing C++
    // in two places, and the tint was duplicated a third time in the Gamma
    // telegraph so changing one silently reverted to the other.
    uint8_t colorR = 200, colorG = 200, colorB = 200, colorA = 255;
    std::string sprite; // SpriteType name; empty falls back to Mimic with a warning
    // Ranged attack (0 fire_cooldown = enemy never shoots). Gamma only for now.
    float fireCooldown = 0.f;
    float fireCooldownMin = 0.f;
    float fireBulletSpeed = 170.f;
    float fireBulletDamage = 40.f;
    float fireBulletLifetime = 3.f;
    float fireBulletRadius = 4.f;
    float fireTelegraphTime = 0.3f;
    std::string balanceGroup = "small";
    float collisionRatio = 1.f;
    EnemyMechanicTuning mechanic;
};
