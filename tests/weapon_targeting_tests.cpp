// tests/weapon_targeting_tests.cpp
// Unit tests for ResolveWeaponTarget (src/systems/weapon_targeting.cpp).
// Covers the four targeting modes (Nearest, Random, LineMax, ReverseDir),
// the empty-query fallback, and RNG determinism. Pure logic over a small
// in-memory flecs world; only the LineMax large-target weight test reads data/ai_config.json.

#include "gtest/gtest.h"
#include "data/data_registry.hpp"
#include "components/tags.hpp"
#include "systems/weapon_targeting.hpp"

#include <cmath>

namespace {

flecs::entity MakeEnemy(flecs::world& w, float x, float y) {
    return w.entity().set<TransformComponent>({x, y}).add<HitboxComponent>().add<HPComponent>();
}

WeaponTargetQuery MakeQuery(flecs::world& w) {
    return w.query_builder<const TransformComponent, const HitboxComponent, const HPComponent>().build();
}

} // namespace

TEST(WeaponTargetingTest, NearestPicksClosestEnemy) {
    flecs::world w;
    MakeEnemy(w, 10.f, 0.f); // closest
    MakeEnemy(w, 100.f, 0.f);
    MakeEnemy(w, 0.f, 200.f);
    auto q = MakeQuery(w);

    uint64_t rng = 12345ULL;
    float dx = 0.f, dy = 0.f;
    bool found = ResolveWeaponTarget(TargetingType::Nearest, 0.f, 0.f, 0.f, 0.f, q, rng, dx, dy);
    EXPECT_TRUE(found);
    EXPECT_NEAR(dx, 1.f, 1e-3f); // points toward (10,0), normalized
    EXPECT_NEAR(dy, 0.f, 1e-3f);
    EXPECT_NEAR(std::hypot(dx, dy), 1.f, 1e-3f);
}

TEST(WeaponTargetingTest, EmptyQueryReturnsFalseWithUnitFallback) {
    flecs::world w;
    auto q = MakeQuery(w); // no enemies

    uint64_t rng = 999ULL;
    float dx = 0.f, dy = 0.f;
    bool found = ResolveWeaponTarget(TargetingType::Nearest, 0.f, 0.f, 0.f, 0.f, q, rng, dx, dy);
    EXPECT_FALSE(found);
    // Fallback still yields a usable unit direction.
    EXPECT_NEAR(std::hypot(dx, dy), 1.f, 1e-3f);
}

TEST(WeaponTargetingTest, LineMaxAimsAtDenserCluster) {
    flecs::world w;
    // Three enemies clustered along +x, one lone enemy along +y.
    MakeEnemy(w, 50.f, 0.f);
    MakeEnemy(w, 70.f, 0.f);
    MakeEnemy(w, 90.f, 0.f);
    MakeEnemy(w, 0.f, 60.f);
    auto q = MakeQuery(w);

    uint64_t rng = 1ULL;
    float dx = 0.f, dy = 0.f;
    bool found = ResolveWeaponTarget(TargetingType::LineMax, 0.f, 0.f, 0.f, 0.f, q, rng, dx, dy);
    EXPECT_TRUE(found);
    EXPECT_GT(dx, 0.7f); // biased toward the +x cluster
    EXPECT_NEAR(std::hypot(dx, dy), 1.f, 1e-3f);
}

TEST(WeaponTargetingTest, LineMaxHitsSmallStationaryTargetAtBucketEdge) {
    flecs::world w;
    MakeEnemy(w, 500.f, 0.f).set<HitboxComponent>({11.f});
    auto q = MakeQuery(w);
    uint64_t rng = 1;
    float dx = 0, dy = 0;
    ASSERT_TRUE(ResolveWeaponTarget(TargetingType::LineMax, 0, 0, 0, 0, q, rng, dx, dy));
    // Perpendicular miss distance must fit the real enemy + bullet radius.
    EXPECT_LE(std::abs(500.f * dy), 13.f);
    EXPECT_GT(dx, 0.f);
}

TEST(WeaponTargetingTest, AimedWeaponsIgnoreTargetsAlreadyKilledThisFrame) {
    flecs::world w;
    MakeEnemy(w, 10.f, 0.f).set<HPComponent>({0, 100});
    MakeEnemy(w, 15.f, 0.f).set<HPComponent>({-10, 100});
    MakeEnemy(w, 0.f, 80.f);
    auto q = MakeQuery(w);
    for (auto mode : {TargetingType::Nearest, TargetingType::LineMax}) {
        uint64_t rng = 1;
        float dx = 0, dy = 0;
        ASSERT_TRUE(ResolveWeaponTarget(mode, 0, 0, 0, 0, q, rng, dx, dy));
        EXPECT_NEAR(dx, 0.f, 1e-5f);
        EXPECT_NEAR(dy, 1.f, 1e-5f);
    }
}

TEST(WeaponTargetingTest, ReverseDirOpposesVelocity) {
    flecs::world w;
    auto q = MakeQuery(w);

    uint64_t rng = 7ULL;
    float dx = 0.f, dy = 0.f;
    bool found = ResolveWeaponTarget(TargetingType::ReverseDir, 0.f, 0.f, 5.f, 0.f, q, rng, dx, dy);
    EXPECT_TRUE(found);
    EXPECT_NEAR(dx, -1.f, 1e-3f);
    EXPECT_NEAR(dy, 0.f, 1e-3f);
}

TEST(WeaponTargetingTest, ReverseDirFailsWhenNearlyStill) {
    flecs::world w;
    auto q = MakeQuery(w);

    uint64_t rng = 7ULL;
    float dx = 0.f, dy = 0.f;
    // Speed below the 0.5 threshold -> no reverse target, fallback direction.
    bool found = ResolveWeaponTarget(TargetingType::ReverseDir, 0.f, 0.f, 0.1f, 0.f, q, rng, dx, dy);
    EXPECT_FALSE(found);
    EXPECT_NEAR(std::hypot(dx, dy), 1.f, 1e-3f);
}

TEST(WeaponTargetingTest, RandomGeneratesRandomUnitVectorAndIsDeterministic) {
    flecs::world w;
    auto q = MakeQuery(w);

    uint64_t rngA = 424242ULL;
    float ax = 0.f, ay = 0.f;
    bool foundA = ResolveWeaponTarget(TargetingType::Random, 0.f, 0.f, 0.f, 0.f, q, rngA, ax, ay);
    EXPECT_TRUE(foundA);
    // Result must be a normalized unit vector.
    EXPECT_NEAR(std::hypot(ax, ay), 1.f, 1e-3f);

    // Same seed -> same random direction (determinism).
    uint64_t rngB = 424242ULL;
    float bx = 0.f, by = 0.f;
    ResolveWeaponTarget(TargetingType::Random, 0.f, 0.f, 0.f, 0.f, q, rngB, bx, by);
    EXPECT_NEAR(ax, bx, 1e-6f);
    EXPECT_NEAR(ay, by, 1e-6f);
}

TEST(WeaponTargetingTest, LineMaxPrefersABossOverAThinnerCrowd) {
    gDataRegistry.loadAll("data/");
    const auto& ai = gDataRegistry.getAiConfig();
    ASSERT_GT(ai.linemaxLargeTargetWeight, 3.f);

    flecs::world w;
    // Three minions along +x; a boss alone along +y.
    MakeEnemy(w, 50.f, 0.f);
    MakeEnemy(w, 70.f, 0.f);
    MakeEnemy(w, 90.f, 0.f);
    w.entity()
        .set<TransformComponent>({0.f, 200.f})
        .set<HitboxComponent>({ai.largeTargetRadius + 20.f})
        .add<HPComponent>();
    auto q = MakeQuery(w);

    uint64_t rng = 1ULL;
    float dx = 0.f, dy = 0.f;
    ASSERT_TRUE(ResolveWeaponTarget(TargetingType::LineMax, 0.f, 0.f, 0.f, 0.f, q, rng, dx, dy));
    EXPECT_GT(dy, 0.7f); // the boss wins even though it is a single body
}

TEST(WeaponTargetingTest, BossShotAimsStraightAtABossOnlyWithinShotRange) {
    flecs::world w;
    auto boss = w.entity().set<TransformComponent>({300.f, 400.f}).set<HitboxComponent>({50.f}).add<HPComponent>();
    boss.add<BossTag>().add<ActiveTag>();
    auto q = w.query_builder<const TransformComponent, const HitboxComponent, const HPComponent>()
                 .with<BossTag>()
                 .with<ActiveTag>()
                 .build();

    float dx = 0.f, dy = 0.f;
    ASSERT_TRUE(ResolveBossShot(0.f, 0.f, 1000.f, 1000.f, q, dx, dy));
    EXPECT_NEAR(dx, 0.6f, 1e-4f); // exactly along player -> boss
    EXPECT_NEAR(dy, 0.8f, 1e-4f);
    EXPECT_FALSE(ResolveBossShot(0.f, 0.f, 1000.f, 100.f, q, dx, dy)); // edge (450) is beyond the shot range

    // A boss moving sideways is led: the bullet aims ahead of it.
    boss.set<VelocityComponent>({200.f, 0.f});
    ASSERT_TRUE(ResolveBossShot(0.f, 0.f, 1000.f, 1000.f, q, dx, dy));
    EXPECT_GT(dx, 0.6f);
}

TEST(WeaponTargetingTest, LineMaxPrefersSingleBossOverMassiveMinionSwarm) {
    gDataRegistry.loadAll("data/");
    const auto& ai = gDataRegistry.getAiConfig();

    flecs::world w;
    // 500 minions clustered along +x. Under old weight=6 (or clamp=100), 500 minions would win.
    // Under two-tier infinite equivalence, 1 boss along +y must win unconditionally.
    for (int i = 1; i <= 500; ++i) {
        MakeEnemy(w, 20.f + static_cast<float>(i), 0.f);
    }
    w.entity()
        .set<TransformComponent>({0.f, 300.f})
        .set<HitboxComponent>({ai.largeTargetRadius + 10.f})
        .add<HPComponent>();
    auto q = MakeQuery(w);

    uint64_t rng = 1ULL;
    float dx = 0.f, dy = 0.f;
    ASSERT_TRUE(ResolveWeaponTarget(TargetingType::LineMax, 0.f, 0.f, 0.f, 0.f, q, rng, dx, dy));
    EXPECT_NEAR(dx, 0.f, 1e-4f);
    EXPECT_NEAR(dy, 1.f, 1e-4f); // Points directly at the boss along +y
}

TEST(WeaponTargetingTest, LineMaxAimsDirectlyAtBossEvenIfMinionIsCloserInSameBucket) {
    gDataRegistry.loadAll("data/");
    const auto& ai = gDataRegistry.getAiConfig();

    flecs::world w;
    // Boss along +y at (0, 200)
    w.entity()
        .set<TransformComponent>({0.f, 200.f})
        .set<HitboxComponent>({ai.largeTargetRadius + 10.f})
        .add<HPComponent>();
    // Closer minion along +y at (0.5f, 50.f) in the same bucket
    MakeEnemy(w, 0.5f, 50.f);

    auto q = MakeQuery(w);
    uint64_t rng = 1ULL;
    float dx = 0.f, dy = 0.f;
    ASSERT_TRUE(ResolveWeaponTarget(TargetingType::LineMax, 0.f, 0.f, 0.f, 0.f, q, rng, dx, dy));
    // Aiming must prioritize the Boss's exact position (0, 200) -> dx == 0, dy == 1
    EXPECT_NEAR(dx, 0.f, 1e-4f);
    EXPECT_NEAR(dy, 1.f, 1e-4f);
}
