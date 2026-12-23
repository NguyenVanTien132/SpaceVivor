#pragma once

// Upgrade card tuning (upgrades.json).

// Per-stack strength of each upgrade card, loaded from upgrades.json.
//
// These are the in-run player power curve. They were compiled-in constants,
// which meant the one set of balance numbers most likely to need iteration
// during playtesting was the one set that required a rebuild to change.
//
// The defaults below are the values the game shipped with, so an absent or
// partially-specified file reproduces the previous behaviour exactly.
struct UpgradeTuningData {
    // Multiplicative bonuses: value = 1 + perStack * stacks
    float allDamagePerStack = 0.10f;
    float xpPerStack = 0.20f;
    float dashDurationPerStack = 0.10f;

    // Reduction bonuses: value = max(floor, 1 - perStack * stacks)
    float allCdrPerStack = 0.15f;
    float allCdrFloor = 0.10f;
    float dashCdrPerStack = 0.10f;
    float dashCdrFloor = 0.10f;
    float ghostFormPerStack = 0.02f;
    float ghostFormFloor = 0.10f;

    // MedDropBoost divides the health-pickup wait by this base per stack, so the
    // multiplier is pow(1 / base, stacks). Values <= 1 would make the upgrade a
    // downgrade, so the loader clamps it.
    float medDropBase = 1.10f;

    // Conditional damage bonuses, applied at damage time.
    float rageCorePerStack = 0.30f; // only while HP fraction is below the threshold
    float rageCoreHpThreshold = 0.50f;
    float weaponSynergyPerStack = 0.05f; // scales with weapons held, not just stacks

    // Bullet-behaviour cards. The three chance cards share one chance stat with
    // the ship passives: chance = ship base + perStack * stacks, clamped to 1.
    float twinVolleyPerStack = 0.08f; // chance of one extra bullet per volley
    int twinVolleyCap = 4;
    float piercingPerStack = 0.08f; // chance a bullet pierces one more target
    int piercingCap = 4;
    float blastPerStack = 0.06f; // chance a hit detonates a small blast
    int blastCap = 4;
    float blastRadius = 50.f;         // world units
    float blastDamageMult = 0.25f;    // fraction of the bullet's damage
    float pointBlankPerStack = 0.10f; // damage bonus to targets close to the ship
    int pointBlankCap = 3;
    float pointBlankRange = 144.f;   // measured to the target's edge
    float frostSlowPerStack = 0.15f; // speed reduction per stack
    float frostFloor = 0.55f;        // lowest speed multiplier frost can reach
    float frostSeconds = 1.2f;
    float frostBossFactor = 0.5f; // bosses get this fraction of the slow

    // Ship passive base chances (Vanguard volley, Lancer pierce, Demolisher blast).
    float shipVolleyBase = 0.16f;
    float shipPierceBase = 0.16f;
    float shipBlastBase = 0.12f;
};
