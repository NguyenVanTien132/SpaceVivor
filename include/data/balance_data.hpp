#pragma once

// Player, world and hazard tuning (balance_config.json).

// Player base stats loaded from balance_config.json.
struct PlayerData {
    float hp = 300.f;
    float speed = 200.f;
    float hitboxRadius = 10.f;
    float visualSize = 10.f;
    float pickupCollectionRadius = 10.f;
    float gemCollectionRadius = 10.f;
    float magnetRadius = 192.f;
    float dashSpeed = 800.f;
    float dashDuration = 1.2f;
    float dashCooldown = 8.f;
    float iframeDuration = 1.5f;
    float dashBufferWindow = 0.1f;
    float acceleration = 10.f; // thrust ramp factor toward max speed
    float drag = 3.f;          // inertial coast decay when no input
    float hudTimeout = 60.f;
    float hudDelay = 1.5f;
    float hudPickupSuppressDuration = 1.5f;
    int weaponDropCount = 3;
    float weaponOwnedOfferBias = 0.15f;
    float weaponRarityWeights[3] = {1.f, 0.5f, 0.25f};
    float weaponPickupLifetime = 120.f;
    // Weapon pickup spawn
    float weaponSpawnMargin = 80.f; // extra distance past viewport diagonal for weapon spawn
    // Revive card parameters
    float reviveHpRestore = 1.f;      // HP set to this value on revive trigger
    float reviveIframeDuration = 2.f; // iframe seconds granted on revive
    // Input zero-vector guards
    float inputDeadzoneThreshold = 0.01f;     // min input vector length before normalizing
    float dashSteerDeadzoneThreshold = 0.01f; // same guard for dash-steer input
    float levelXpBase = 50.f;
    float levelXpExponent = 1.25f;
    // Radius around the player within which proximity to an enemy or enemy
    // bullet suppresses the upgrade HUD from opening.
    float hudSuppressRadius = 150.f;
    // Seconds the world stays frozen after an upgrade card is chosen or skipped, so
    // the player can find the ship again. 0 resumes on the next frame.
    float hudResumeDelay = 0.f;
};

// Per-tier gem parameters.
struct GemTierData {
    int tier = 1;
    float experience = 1.f;
    float lifetime = 30.f;
    float hitboxRadius = 3.f;
};

// Physics and collision parameters loaded from balance_config.json.
struct PhysicsData {
    float spatialHashCellSize = 128.f;
    float enemySeparationStrength = 400.f; // px/s^2 per pixel of overlap
    float bulletQueryPadding = 40.f;       // broad-phase margin for bullet→enemy queries
};

// Camera parameters loaded from balance_config.json.
struct CameraData {
    float followSpeed = 8.f;
    int baseWidth = 1280;
    int baseHeight = 720;
    float zoom = 1.f;
};

// Gem magnet pull config loaded from balance_config.json.
struct MagnetConfigData {
    float maxSpeed = 1000.f;             // px/s at player center
    float stallDistSqThreshold = 0.001f; // skip update if dist² < this (gem on player)
    float easingMinSpeedFraction = 0.1f; // minimum speed fraction at field edge
    float easingAccelWeight = 0.9f;      // quadratic acceleration weight (1 - min)
    // A gem already caught by the magnet flies at max(maxSpeed * mult, min).
    float magnetizedSpeedMult = 3.f;
    float magnetizedSpeedMin = 3000.f;
};

// Health pickup spawn config loaded from balance_config.json.
struct HealthPickupConfigData {
    float waitMin = 20.f;
    float waitMax = 40.f;
    float probability = 0.7f;
    int maxCount = 3;
    float healAmount = 75.f;
    float size = 8.f;
    float hitboxRadius = 8.f;
    float lifetime = 0.f; // seconds before an uncollected kit vanishes; 0 = never
};

// Magnet boost spawn config loaded from balance_config.json.
struct MagnetBoostConfigData {
    int gemThreshold = 40;
    float waitMin = 10.f;
    float waitMax = 20.f;
    float postSpawnDelay = 30.f;
    int maxCount = 1;
    float size = 8.f;
    float hitboxRadius = 8.f;
    float lifetime = 0.f; // seconds before an uncollected magnet vanishes; 0 = never
};

// EC formula config.
struct ECFormulaData {
    float M = 1000.f;
    float r = 0.03f;
    float w = 0.65f;
    float k = 40.f;
    float B = 5.f;
};

// Gem visual config.
struct GemTierVisualData {
    float size = 5.f;
};

struct GemVisualsData {
    GemTierVisualData t1 = {5.f};
    GemTierVisualData t2 = {7.f};
    GemTierVisualData t3 = {9.f};
    float scatter = 10.f;
};

// Gem drop tier-shift config: threat level shifts drop weight toward higher tiers.
struct GemDropConfigData {
    float tierShiftPerLevel = 0.5f;
};

// Contact damage config.
struct ContactDamageData {
    float tickInterval = 0.5f;
    float sizeCoeff = 0.75f;
    float queryRadiusExtra = 80.f; // extra radius added to player hitbox for spatial query
};

// Damage reduction applied only while an enemy is performing its dash action.
struct EnemyDashDamageReductionData {
    float bossReduction = 0.60f;
    float regularEnemyReduction = 0.40f;
};

// Environmental hazard tuning (balance_config.json "hazards").
struct HazardTuningData {
    // Asteroids. The active cap ramps from startCount by countPerLevel per threat level
    // and never exceeds maxCount (pool limit).
    int asteroidMaxCount = 30;
    int asteroidStartCount = 30;
    float asteroidCountPerLevel = 0.f;
    int asteroidUnlockLevel = 1;
    float asteroidFirstDelay = 5.f;
    float asteroidSpawnMin = 0.6f / 0.7f;
    float asteroidSpawnMax = 1.0f / 0.7f;
    float asteroidSpeedMin = 44.f;
    float asteroidSpeedMax = 76.f;
    float asteroidRadiusMin = 14.f;
    float asteroidRadiusMax = 32.f;
    float asteroidDamage = 34.f;
    float asteroidDamageCap = 150.f;
    float asteroidSpawnMargin = 80.f; // unscaled distance past the camera edge where a rock appears
    // Black holes.
    int blackHoleMaxCount = 3;
    int blackHoleUnlockLevel = 1;
    float blackHoleFirstDelay = 46.f;
    float blackHoleSpawnMin = 46.f;
    float blackHoleSpawnMax = 66.f;
    float blackHoleDamage = 88.f;
    float blackHoleSpawnDistanceMin = 340.f; // from the player it is placed around
    float blackHoleSpawnDistanceMax = 440.f;
    // Mines laid by bosses (mine ring), regular enemies (Bomber) and the Demolisher.
    // Radii are unscaled; the spawn multiplies them by the world size scale.
    int bossMineMaxCount = 128;
    float bossMineDamage = 62.f;
    float bossMineLifetime = 60.f;
    float bossMineArmingSeconds = 0.75f;
    float bossMineWarningSeconds = 0.85f;
    float bossMineSensorRadius = 170.f;
    float bossMineBlastRadius = 118.f;
    int enemyMineMaxCount = 16;
    float enemyMineDamage = 45.f;
    float enemyMineLifetime = 18.f;
    float enemyMineArmingSeconds = 0.5f;
    float enemyMineWarningSeconds = 0.7f;
    float enemyMineSensorRadius = 125.f;
    float enemyMineBlastRadius = 85.f;
};
