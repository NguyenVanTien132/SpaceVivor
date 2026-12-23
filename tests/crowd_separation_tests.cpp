#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include "core/ecs_world.hpp"
#include "core/spatial_hash.hpp"
#include "data/data_registry.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"
#include "systems/spatial_hash_system.hpp"
#include "systems/collision_system.hpp"
#include "components/special_enemies.hpp"

namespace {
class CrowdSeparationTest : public ::testing::Test {
protected:
    flecs::world world;
    void SetUp() override {
        gDataRegistry.loadAll("data/");
        PhaseCollision = world.entity("PhaseCollision").add(flecs::Phase).depends_on(flecs::OnUpdate);
        gSpatialHash.reset(2.f);
        RegisterCollisionSystem(world);
        RegisterSpatialHashSystem(world);
    }
    void TearDown() override { gSpatialHash.reset(128.f); }
    flecs::entity Enemy(float x, float y) {
        return world.entity()
            .add<EnemyTag>()
            .add<ActiveTag>()
            .set<TransformComponent>({x, y})
            .set<VelocityComponent>({40, 20})
            .set<HitboxComponent>({10})
            .add<SeparationForceComponent>();
    }
};
} // namespace
TEST_F(CrowdSeparationTest, CoincidentHullsSeparateWithoutChangingControllerVelocity) {
    auto a = Enemy(0, 0), b = Enemy(0, 0);
    for (int i = 0; i < 60; ++i)
        world.progress(1.f / 60);
    const auto& pa = a.get<TransformComponent>();
    const auto& pb = b.get<TransformComponent>();
    EXPECT_TRUE(std::isfinite(pa.x) && std::isfinite(pa.y) && std::isfinite(pb.x) && std::isfinite(pb.y));
    EXPECT_NEAR(std::hypot(pa.x - pb.x, pa.y - pb.y), 29.f, .1f);
    EXPECT_FLOAT_EQ(a.get<VelocityComponent>().vx, 40);
    EXPECT_FLOAT_EQ(b.get<VelocityComponent>().vy, 20);
    EXPECT_NEAR(pa.x + pb.x, 0, .001f);
    EXPECT_NEAR(pa.y + pb.y, 0, .001f);
}
TEST_F(CrowdSeparationTest, CombatHashContainsCorrectedPositionsInSameTick) {
    auto a = Enemy(0, 0), b = Enemy(0, 0);
    for (int i = 0; i < 60; ++i)
        world.progress(1.f / 60);
    for (auto e : {a, b}) {
        const auto& p = e.get<TransformComponent>();
        std::vector<flecs::entity_t> found;
        gSpatialHash.query(p.x, p.y, .1f, found);
        EXPECT_NE(std::find(found.begin(), found.end(), e.id()), found.end());
    }
}
TEST_F(CrowdSeparationTest, BossSeparatesFromRegularAndHollowEnemiesWithoutSeparationComponent) {
    auto a = Enemy(0, 0), h = Enemy(0, 0), boss = Enemy(0, 0);
    h.add<HollowTag>();
    boss.remove<SeparationForceComponent>().add<BossTag>();
    boss.set<HitboxComponent>({30});
    for (int i = 0; i < 120; ++i)
        world.progress(1.f / 60);
    const auto b = boss.get<TransformComponent>();
    for (auto e : {a, h}) {
        const auto p = e.get<TransformComponent>();
        EXPECT_NEAR(std::hypot(p.x - b.x, p.y - b.y), 58.f, .1f);
    }
    EXPECT_FALSE(boss.has<SeparationForceComponent>());
    EXPECT_FLOAT_EQ(boss.get<VelocityComponent>().vx, 40);
}
TEST_F(CrowdSeparationTest, HollowStillIgnoresOrdinaryCrowdSeparation) {
    auto a = Enemy(0, 0), h = Enemy(0, 0);
    h.add<HollowTag>();
    world.progress(1.f / 60);
    EXPECT_FLOAT_EQ(a.get<TransformComponent>().x, 0);
    EXPECT_FLOAT_EQ(h.get<TransformComponent>().y, 0);
}
// EnemyCrowdSeparation runs before SpatialHashSystem, so it queries cells built from the
// positions of the previous step. A neighbour that has crossed a cell border since then
// must still be found, and both hulls pushed apart by the same amount.
TEST_F(CrowdSeparationTest, FindsNeighbourThatCrossedACellBorderSinceTheHashWasBuilt) {
    gSpatialHash.reset(128.f);
    auto a = Enemy(91, 0), b = Enemy(139, 0);
    world.progress(.05f); // hulls 48 apart: no push; the hash now holds b right of the border at x = 128
    ASSERT_FLOAT_EQ(a.get<TransformComponent>().x, 91);
    ASSERT_FLOAT_EQ(b.get<TransformComponent>().x, 139);
    b.set<VelocityComponent>({-400, 0});
    b.get_mut<TransformComponent>().x = 119; // one step of movement at that speed, across the border
    world.progress(.05f);
    const float pushedA = 91 - a.get<TransformComponent>().x;
    const float pushedB = b.get<TransformComponent>().x - 119;
    EXPECT_GT(pushedA, 0.f);
    EXPECT_GT(pushedB, 0.f);
    EXPECT_NEAR(pushedA, pushedB, 1e-4f);
}
// A body that jumped farther than one cell (the director repositions far enemies) does not
// widen every query: it is picked up one step later, once the hash holds its new place.
TEST_F(CrowdSeparationTest, FarJumpIsResolvedOnTheNextStep) {
    gSpatialHash.reset(128.f);
    auto a = Enemy(0, 0), b = Enemy(5000, 0);
    world.progress(.05f);
    b.get_mut<TransformComponent>().x = 20;
    world.progress(.05f);
    world.progress(.05f);
    EXPECT_LT(a.get<TransformComponent>().x, 0.f);
    EXPECT_GT(b.get<TransformComponent>().x, 20.f);
}
// The pool hands a released slot, entity id included, to the next enemy, so the position remembered
// for that id can belong to the previous owner. A gap the body could not have covered at its own
// speed is not a move and must not widen every query: the body is picked up one step later.
TEST_F(CrowdSeparationTest, GapOnAReusedSlotDoesNotWidenTheQueries) {
    gSpatialHash.reset(128.f);
    auto a = Enemy(91, 0), b = Enemy(139, 0);
    world.progress(.05f);
    b.get_mut<TransformComponent>().x = 119; // 20 away in one step; at its speed of 45 it covers 2.2
    world.progress(.05f);
    EXPECT_FLOAT_EQ(a.get<TransformComponent>().x, 91); // a still queries only its own cell
    EXPECT_GT(b.get<TransformComponent>().x, 119.f);    // b finds a where the hash holds it
    world.progress(.05f);
    EXPECT_LT(a.get<TransformComponent>().x, 91.f);
}
TEST_F(CrowdSeparationTest, PauseDoesNotMoveCrowds) {
    auto a = Enemy(0, 0), b = Enemy(0, 0);
    world.set_time_scale(0);
    world.progress(1.f / 60);
    EXPECT_FLOAT_EQ(a.get<TransformComponent>().x, 0);
    EXPECT_FLOAT_EQ(b.get<TransformComponent>().y, 0);
}
TEST_F(CrowdSeparationTest, CrowdPressedTogetherKeepsBoundedOverlap) {
    // Mimics chase a still player at their data speed (200/s). A per-neighbour mean push does not
    // grow with the crowd, so the pile used to keep compressing; then every broad phase is O(N^2).
    gSpatialHash.reset(128.f);
    constexpr int kCount = 400;
    std::vector<flecs::entity> crowd;
    for (int i = 0; i < kCount; ++i) {
        const float angle = 6.2831853f * static_cast<float>(i) / kCount;
        const float ring = 500.f + static_cast<float>(i % 7) * 25.f;
        crowd.push_back(Enemy(std::cos(angle) * ring, std::sin(angle) * ring));
    }
    const float step = 200.f / 60.f;
    for (int frame = 0; frame < 600; ++frame) {
        for (auto e : crowd) {
            auto& p = e.get_mut<TransformComponent>();
            const float d = std::hypot(p.x, p.y);
            const float move = std::min(step, d);
            if (d > 0.f) {
                p.x -= p.x / d * move;
                p.y -= p.y / d * move;
            }
        }
        world.progress(1.f / 60);
    }
    int overlapping = 0;
    for (size_t i = 0; i < crowd.size(); ++i)
        for (size_t j = i + 1; j < crowd.size(); ++j) {
            const auto& a = crowd[i].get<TransformComponent>();
            const auto& b = crowd[j].get<TransformComponent>();
            if (std::hypot(a.x - b.x, a.y - b.y) < 20.f) // hulls of radius 10 intersect
                overlapping += 2;
        }
    const float perEnemy = static_cast<float>(overlapping) / kCount;
    EXPECT_LT(perEnemy, 12.f) << "each enemy overlaps " << perEnemy << " others";
}
