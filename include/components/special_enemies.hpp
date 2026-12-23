#pragma once
#include "data/data_types.hpp"
#include "core/spatial_hash.hpp"
#include <vector>

struct SpecialEnemyState {
    EnemyMechanicTuning tuning;
    uint64_t rock = 0;
    bool initialized = false, carrying = false, winding = false, armed = false;
    float timer = 0.f, cooldown = 0.f, searchTimer = 0.f;
    float facing = 0.f, aimX = 1.f, aimY = 0.f;
    float anchorX = 0.f, anchorY = 0.f, lastX = 0.f, lastY = 0.f;
    float sampleTime = 0.f;
    // Bomber: armed = winding up (stationary, telegraphing); lunging = dashing
    // along the locked direction; minesLaid = its single mine is already down;
    // detonate = this death is the bomber's own blast, not a kill by the player.
    bool lunging = false, minesLaid = false, detonate = false;
    float lungeX = 1.f, lungeY = 0.f;
    // Sonic: stopped = parked at the camera edge; shotsFired counts finished waves
    // (the shooter resumes chasing once they are all used); timer = seconds to the next.
    bool stopped = false;
    int shotsFired = 0;
};

// Generation-valid ownership; pooled rocks reset these fields with AsteroidHazard.
struct PoisonTrailSegment {
    float x1, y1, x2, y2, radius, age, lifetime, warning, dps, cooldownSlow;
    uint64_t source = 0;
    float cooldownSlowSeconds = 1.f;
};
// Fan-shaped wave. The front is at speed * age; each target is swept (and slowed)
// once, by slow scaled with its distance from the source at that moment.
struct SonicWave {
    float x, y, dirX, dirY, halfAngle, speed, lifetime, slow, slowSeconds, falloff;
    float age = 0.f;
    uint64_t source = 0;
    std::vector<uint64_t> swept;
    float range() const { return speed * lifetime; }
};
struct SuicideBomb {
    float x, y, remaining, fuse, radius, damage, effectRemaining = 0.f;
    bool exploded = false;
};
struct SpecialEnemyWorld {
    std::vector<PoisonTrailSegment> trails;
    std::vector<SuicideBomb> bombs;
    std::vector<SonicWave> waves;
    SpatialHash poisonGrid{64.f};
};
struct PoisonExposure {
    float pending = 0.f, elapsed = 0.f;
};
