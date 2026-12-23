#pragma once

#include "flecs.h"
#include <array>
#include <cstddef>
#include <unordered_set>
#include <vector>

// Object pool types.
enum class PoolType {
    Enemy = 0,
    Bullet = 1,
    Gem = 2,
    HealthPickup = 3,
    MagnetBoost = 4,
    DamageText = 5,
    Asteroid = 6,
    Mine = 7,
    BlackHole = 8,
    COUNT = 9
};

// Pre-allocation sizes sized for peak enemy and projectile counts.
constexpr int POOL_SIZE_ENEMY = 2048;
constexpr int POOL_SIZE_BULLET = 4096;
constexpr int POOL_SIZE_GEM = 1024;
constexpr int POOL_SIZE_HEALTHPICKUP = 16; // max 3 active, small reserve
constexpr int POOL_SIZE_MAGNETBOOST = 4;   // max 1 active, small reserve
constexpr int POOL_SIZE_DAMAGETEXT = 128;
constexpr int POOL_SIZE_ASTEROID = 30;
constexpr int POOL_SIZE_MINE = 160;    // player 10 + boss ring up to 128 + enemy up to 16
constexpr int POOL_SIZE_BLACKHOLE = 8; // 3 environment + up to 4 from the BlackHole Gun

class PoolManager {
public:
    void init(flecs::world& world);

    // Borrow an entity from the pool. Caller must add ActiveTag + set component values.
    flecs::entity acquire(PoolType type);

    // Return entity to pool: removes ActiveTag, resets component values.
    void release(flecs::entity e, PoolType type);

    // How many entities are currently idle in the pool.
    int available(PoolType type) const;

    // Total entities allocated for this pool type.
    int total(PoolType type) const;
    int acquireFailures() const { return acquireFailures_; }

#ifdef SPACEVIVOR_DEVTOOL
    // Only acquire() follows the mode. release() follows where the entity came from,
    // so switching mid-run is safe for entities that are already live.
    void setDirectMode(bool on) { directMode_ = on; }
    bool directMode() const { return directMode_; }
    uint64_t directCreated() const { return directCreated_; }
    uint64_t directDestroyed() const { return directDestroyed_; }
#endif

private:
    static constexpr size_t kCount = static_cast<size_t>(PoolType::COUNT);

    std::array<std::vector<flecs::entity>, kCount> free_;

    // Mirrors free_ membership. Structural ops are deferred during system
    // iteration, so has<ActiveTag>() can't detect a same-frame double release;
    // this set can.
    std::array<std::vector<char>, kCount> inFree_;

    std::array<int, kCount> total_{};
    int acquireFailures_ = 0;
    flecs::world* world_ = nullptr;

#ifdef SPACEVIVOR_DEVTOOL
    bool directMode_ = false;
    uint64_t directCreated_ = 0;
    uint64_t directDestroyed_ = 0;
    std::array<std::unordered_set<flecs::entity_t>, kCount> directLive_; // full ids, safe across recycling
    std::array<std::vector<char>, kCount> owned_;                        // prewarmed, never destroyed
#endif

    void prewarm(PoolType type, int count);
    flecs::entity makeEntity(PoolType type);
    void resetForAcquire(PoolType type, flecs::entity e);
};

extern PoolManager gPoolManager;
