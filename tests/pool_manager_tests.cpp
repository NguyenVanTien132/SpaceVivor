#include "gtest/gtest.h"
#include "core/pool_manager.hpp"
#include "components/tags.hpp"
#include "components/hazards.hpp"
#include "components/vfx.hpp"
#include "components/transform.hpp"
#include "components/rendering.hpp"
#include <cstdint>
#include <iostream>

TEST(PoolManagerTest, BasicInitAcquireRelease) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    int initAvailable = pm.available(PoolType::DamageText);
    EXPECT_GT(initAvailable, 0);

    flecs::entity e = pm.acquire(PoolType::DamageText);
    EXPECT_TRUE(e.is_valid());
    EXPECT_EQ(pm.available(PoolType::DamageText), initAvailable - 1);

    pm.release(e, PoolType::DamageText);
    EXPECT_EQ(pm.available(PoolType::DamageText), initAvailable);
}

TEST(PoolManagerTest, SafetyGuards) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    flecs::entity e = pm.acquire(PoolType::DamageText);
    int countAfterAcquire = pm.available(PoolType::DamageText);

    pm.release(e, PoolType::DamageText);
    EXPECT_EQ(pm.available(PoolType::DamageText), countAfterAcquire + 1);

    pm.release(e, PoolType::DamageText);
    EXPECT_EQ(pm.available(PoolType::DamageText), countAfterAcquire + 1);
}

TEST(PoolManagerTest, PoolExhaustionAndRecovery) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    int count = pm.available(PoolType::MagnetBoost);
    EXPECT_GT(count, 0);

    std::vector<flecs::entity> acquired;
    for (int i = 0; i < count; ++i) {
        flecs::entity e = pm.acquire(PoolType::MagnetBoost);
        EXPECT_TRUE(e.is_valid());
        acquired.push_back(e);
    }

    EXPECT_EQ(pm.available(PoolType::MagnetBoost), 0);
    flecs::entity exhausted = pm.acquire(PoolType::MagnetBoost);
    EXPECT_FALSE(exhausted.is_valid());

    pm.release(acquired.back(), PoolType::MagnetBoost);
    EXPECT_EQ(pm.available(PoolType::MagnetBoost), 1);

    flecs::entity recovered = pm.acquire(PoolType::MagnetBoost);
    EXPECT_TRUE(recovered.is_valid());
    EXPECT_EQ(recovered.id(), acquired.back().id());
}

TEST(PoolManagerTest, MultiPoolIsolation) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    int enemyCount = pm.available(PoolType::Enemy);
    int bulletCount = pm.available(PoolType::Bullet);

    flecs::entity enemy = pm.acquire(PoolType::Enemy);
    EXPECT_TRUE(enemy.is_valid());
    EXPECT_EQ(pm.available(PoolType::Enemy), enemyCount - 1);
    EXPECT_EQ(pm.available(PoolType::Bullet), bulletCount);

    flecs::entity bullet = pm.acquire(PoolType::Bullet);
    EXPECT_TRUE(bullet.is_valid());
    EXPECT_EQ(pm.available(PoolType::Enemy), enemyCount - 1);
    EXPECT_EQ(pm.available(PoolType::Bullet), bulletCount - 1);

    pm.release(enemy, PoolType::Enemy);
    EXPECT_EQ(pm.available(PoolType::Enemy), enemyCount);
    EXPECT_EQ(pm.available(PoolType::Bullet), bulletCount - 1);

    pm.release(bullet, PoolType::Bullet);
    EXPECT_EQ(pm.available(PoolType::Enemy), enemyCount);
    EXPECT_EQ(pm.available(PoolType::Bullet), bulletCount);
}

TEST(PoolManagerTest, RecycledEnemyDropsTransientCombatComponents) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    flecs::entity enemy = pm.acquire(PoolType::Enemy);
    ASSERT_TRUE(enemy.is_valid());
    enemy.add<ActiveTag>();
    enemy.add<DeadTag>();
    enemy.set<FlashComponent>({0.4f, 0.4f, 255, 60, 60});

    pm.release(enemy, PoolType::Enemy);
    flecs::entity recycled = pm.acquire(PoolType::Enemy);
    ASSERT_TRUE(recycled.is_valid());
    EXPECT_EQ(recycled.id(), enemy.id());
    EXPECT_FALSE(recycled.has<DeadTag>());
    EXPECT_FALSE(recycled.has<FlashComponent>());
}

// ---------------------------------------------------------------------------
// Risk Verification: Entity ID used as vector<char> index in inFree_
// Flecs entity IDs are 64-bit but the low 32 bits encode the entity index.
// After prewarm in a fresh world, all pool entities are allocated sequentially
// so their low-32-bit index must be small and suitable for vector indexing.
// ---------------------------------------------------------------------------

TEST(PoolManagerTest, EntityIdSafetyCheck) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    constexpr uint32_t kMaxSafeIndex = 16384u;

    const int count = pm.available(PoolType::Bullet);
    std::vector<flecs::entity> acquired;
    acquired.reserve(count);

    uint32_t maxIdSeen = 0u;
    bool anyUnsafe = false;

    for (int i = 0; i < count; ++i) {
        flecs::entity e = pm.acquire(PoolType::Bullet);
        ASSERT_TRUE(e.is_valid());
        acquired.push_back(e);

        const uint32_t idx = static_cast<uint32_t>(e.id());
        if (idx > maxIdSeen)
            maxIdSeen = idx;
        if (idx >= kMaxSafeIndex) {
            anyUnsafe = true;
            std::cerr << "[EntityIdSafetyCheck] UNSAFE entity id=" << e.id() << " idx32=" << idx
                      << " >= limit=" << kMaxSafeIndex << "\n";
        }
    }

    for (auto& e : acquired)
        pm.release(e, PoolType::Bullet);

    std::cout << "[EntityIdSafetyCheck] Bullet pool=" << count << "  max_idx32=" << maxIdSeen
              << "  safe_limit=" << kMaxSafeIndex << "\n";

    EXPECT_FALSE(anyUnsafe) << "One or more entity IDs exceed safe vector index range";
    EXPECT_LT(maxIdSeen, kMaxSafeIndex);
}

TEST(PoolManagerTest, InFreeVectorBoundsCheck) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    const std::vector<PoolType> types = {PoolType::Enemy,        PoolType::Bullet,      PoolType::Gem,
                                         PoolType::HealthPickup, PoolType::MagnetBoost, PoolType::DamageText,
                                         PoolType::Asteroid,     PoolType::Mine,        PoolType::BlackHole};

    for (PoolType pt : types) {
        const int count = pm.available(pt);
        std::vector<flecs::entity> acquired;
        acquired.reserve(count);

        for (int i = 0; i < count; ++i)
            acquired.push_back(pm.acquire(pt));

        EXPECT_EQ(pm.available(pt), 0);

        for (auto& e : acquired) {
            pm.release(e, pt);
            pm.release(e, pt);
        }

        EXPECT_EQ(pm.available(pt), count)
            << "Pool type " << static_cast<int>(pt) << " count mismatch after full cycle";
    }
}

TEST(PoolManagerTest, ReclaimedEntitiesLoseHazardPoliciesAndMotionState) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    flecs::entity enemy = pm.acquire(PoolType::Enemy);
    enemy.add<ActiveTag>()
        .set<ContactDamageScale>({0.9f})
        .set<HazardKillOutcome>({false, false, false})
        .set<HazardSlowEffect>({2.f, 0.5f})
        .set<HazardMotionState>({});
    pm.release(enemy, PoolType::Enemy);
    flecs::entity enemyAgain = pm.acquire(PoolType::Enemy);
    EXPECT_FALSE(enemyAgain.has<ContactDamageScale>());
    EXPECT_FALSE(enemyAgain.has<HazardKillOutcome>());
    EXPECT_FALSE(enemyAgain.has<HazardSlowEffect>());
    EXPECT_FALSE(enemyAgain.has<HazardMotionState>());
    pm.release(enemyAgain, PoolType::Enemy);

    flecs::entity health = pm.acquire(PoolType::HealthPickup);
    health.add<ActiveTag>().set<VelocityComponent>({40.f, -15.f}).set<HazardMotionState>({}).add<HazardPickupDrift>();
    pm.release(health, PoolType::HealthPickup);
    flecs::entity healthAgain = pm.acquire(PoolType::HealthPickup);
    EXPECT_FALSE(healthAgain.has<VelocityComponent>());
    EXPECT_FALSE(healthAgain.has<HazardMotionState>());
    EXPECT_FALSE(healthAgain.has<HazardPickupDrift>());
    pm.release(healthAgain, PoolType::HealthPickup);
}
