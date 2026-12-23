#include "gtest/gtest.h"
#include "core/spatial_hash.hpp"

#include <algorithm>
#include <limits>
#include <vector>

TEST(SpatialHashTest, BasicInsertAndQuery) {
    SpatialHash sh(100.f); // 100x100 cell size
    sh.clear();

    // Insert entity 1 at (50, 50) with radius 10
    sh.insert(1, 50.f, 50.f, 10.f);
    // Insert entity 2 at (150, 50) with radius 10 (next cell horizontally)
    sh.insert(2, 150.f, 50.f, 10.f);
    // Insert entity 3 at (50, 150) with radius 10 (next cell vertically)
    sh.insert(3, 50.f, 150.f, 10.f);

    std::vector<flecs::entity_t> results;

    // Query near entity 1
    sh.query(50.f, 50.f, 20.f, results);
    EXPECT_EQ(results.size(), 1);
    EXPECT_EQ(results[0], 1);

    // Query near boundary that spans cells
    results.clear();
    sh.query(95.f, 50.f, 10.f, results);
    // Query range covers cell 0,0 and 1,0, so it should find both 1 and 2
    EXPECT_EQ(results.size(), 2);
    EXPECT_TRUE(std::find(results.begin(), results.end(), 1) != results.end());
    EXPECT_TRUE(std::find(results.begin(), results.end(), 2) != results.end());

    // Clear and query
    sh.clear();
    results.clear();
    sh.query(50.f, 50.f, 100.f, results);
    EXPECT_TRUE(results.empty());
}

TEST(SpatialHashTest, CellSizeBoundaryQuery) {
    SpatialHash sh(50.f);
    sh.clear();

    sh.insert(10, 25.f, 25.f, 5.f);
    sh.insert(20, 75.f, 75.f, 5.f);

    std::vector<flecs::entity_t> results;
    // Query completely outside cells (0,0) and (1,1) should be empty
    sh.query(125.f, 125.f, 2.f, results);
    EXPECT_TRUE(results.empty());

    // Query spanning cell boundaries should touch both and return both entities
    results.clear();
    sh.query(50.f, 50.f, 30.f, results);
    EXPECT_EQ(results.size(), 2);
}

TEST(SpatialHashTest, EmptyQuery) {
    SpatialHash sh(100.f);
    sh.clear();
    std::vector<flecs::entity_t> results;
    sh.query(0.f, 0.f, 500.f, results);
    EXPECT_TRUE(results.empty());
}

TEST(SpatialHashTest, ResetGrid) {
    SpatialHash sh(100.f);
    sh.clear();
    sh.insert(42, 50.f, 50.f, 10.f);

    std::vector<flecs::entity_t> results;
    sh.query(50.f, 50.f, 20.f, results);
    EXPECT_EQ(results.size(), 1);
    EXPECT_EQ(results[0], 42);

    // Reset with new cell size
    sh.reset(200.f);
    EXPECT_FLOAT_EQ(sh.cellSize(), 200.f);
    EXPECT_EQ(sh.activeCells(), 0);

    // Re-insert and query
    sh.insert(42, 50.f, 50.f, 10.f);
    results.clear();
    sh.query(50.f, 50.f, 20.f, results);
    EXPECT_EQ(results.size(), 1);
    EXPECT_EQ(results[0], 42);
}

TEST(SpatialHashTest, ExtremeCoordinates) {
    SpatialHash sh(100.f);
    sh.clear();

    // Insert at negative coordinates and huge positive coordinates
    sh.insert(1, -1000.f, -2000.f, 5.f);
    sh.insert(2, 1000000.f, 2000000.f, 5.f);

    std::vector<flecs::entity_t> results;
    sh.query(-1000.f, -2000.f, 10.f, results);
    EXPECT_EQ(results.size(), 1);
    EXPECT_EQ(results[0], 1);

    results.clear();
    sh.query(1000000.f, 2000000.f, 10.f, results);
    EXPECT_EQ(results.size(), 1);
    EXPECT_EQ(results[0], 2);
}

TEST(SpatialHashTest, Deduplication) {
    SpatialHash sh(50.f);
    sh.clear();

    // Insert an entity that spans multiple cells: (25, 25) with radius 60
    // This will touch cells (0,0), (1,0), (0,1), (1,1) etc.
    sh.insert(100, 25.f, 25.f, 60.f);

    std::vector<flecs::entity_t> results;
    // Query a range that spans all those cells
    sh.query(25.f, 25.f, 100.f, results);

    // The entity 100 should only be returned once despite overlapping multiple cells
    EXPECT_EQ(results.size(), 1);
    EXPECT_EQ(results[0], 100);
}

// ============================================================
// Broadphase soundness
//
// A broadphase is allowed to return extra candidates, but it must never miss a
// pair that genuinely overlaps — a false negative is a collision the game
// silently fails to detect. The risk case is an entity larger than one cell: a
// maximum-size boss reaches 72px against a 128px grid, so it spans multiple
// cells and a naive implementation that only hashed the centre would drop it.
//
// insert() rasterizes each entity across every cell its radius touches and
// query() expands by the querier's own radius, so the two ranges always meet.
// These tests assert that property directly instead of trusting the reasoning.
// ============================================================

namespace {

struct HashTestEntity {
    flecs::entity_t id;
    float x, y, radius;
};

bool CirclesOverlap(const HashTestEntity& a, const HashTestEntity& b, float pad) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float reach = a.radius + b.radius + pad;
    return (dx * dx + dy * dy) <= (reach * reach);
}

} // namespace

TEST(SpatialHashTest, NeverMissesAnOverlappingPair) {
    // Radii span the whole shipped range: small gems through a maximum-size boss,
    // against the production 128px cell size.
    const float kCellSize = 128.f;
    const float kQueryPad = 80.f; // collision_query_padding

    SpatialHash sh(kCellSize);
    sh.clear();

    std::vector<HashTestEntity> entities;
    // Deterministic pseudo-random layout — a fixed pattern rather than an RNG so
    // a failure is reproducible from the test name alone.
    for (int i = 0; i < 600; ++i) {
        const float x = static_cast<float>((i * 137) % 2000);
        const float y = static_cast<float>((i * 89) % 2000);
        // Cycle through small, medium and boss-sized radii.
        const float r = 5.f + static_cast<float>((i * 31) % 80);
        entities.push_back({static_cast<flecs::entity_t>(i + 1), x, y, r});
    }

    for (const auto& e : entities)
        sh.insert(e.id, e.x, e.y, e.radius);

    std::vector<flecs::entity_t> results;
    int checkedPairs = 0;

    for (const auto& q : entities) {
        results.clear();
        sh.query(q.x, q.y, q.radius + kQueryPad, results);

        for (const auto& other : entities) {
            if (other.id == q.id)
                continue;
            if (!CirclesOverlap(q, other, kQueryPad))
                continue;

            ++checkedPairs;
            const bool found = std::find(results.begin(), results.end(), other.id) != results.end();
            EXPECT_TRUE(found) << "broadphase missed an overlapping pair: querier " << q.id << " (r=" << q.radius
                               << ") did not see " << other.id << " (r=" << other.radius << ")";
        }
    }

    // Guard against the assertions above being vacuous.
    EXPECT_GT(checkedPairs, 0) << "test layout produced no overlapping pairs";
}

TEST(SpatialHashTest, FindsAnEntityLargerThanOneCell) {
    // Boss-sized entity against the production cell size, positioned so that its
    // centre sits two cells away from the querier and only its radius reaches.
    const float kCellSize = 128.f;
    SpatialHash sh(kCellSize);
    sh.clear();

    const float bossRadius = 72.f;          // shipped boss hard_size
    const float querierReach = 15.f + 80.f; // player radius + collision padding

    // Player queries from the origin, so it searches cells floor(-95/128) = -1
    // through floor(95/128) = 0.
    //
    // The boss centre sits at x=165, i.e. cell floor(165/128) = 1 — outside the
    // searched range. Only the rasterized insert puts it in cell 0 as well
    // (it spans floor(93/128)=0 through floor(237/128)=1), which is what makes
    // it findable. Hashing the centre cell alone would silently drop this pair.
    sh.insert(1, 165.f, 0.f, bossRadius);

    std::vector<flecs::entity_t> results;
    sh.query(0.f, 0.f, querierReach, results);

    // Surfaces are 165 - 72 - 15 = 78px apart, inside the 80px padding.
    ASSERT_EQ(results.size(), 1u) << "boss centre cell is outside the queried range; its radius must still reach";
    EXPECT_EQ(results[0], 1u);

    // Far enough away that no overlap exists: 15 + 72 + 80 = 167 < 300.
    sh.clear();
    sh.insert(2, 300.f, 0.f, bossRadius);
    results.clear();
    sh.query(0.f, 0.f, querierReach, results);
    EXPECT_TRUE(results.empty()) << "expected no hit at this distance";
}

// A float that int cannot hold must never reach the cell cast. Before the guard, MSVC
// turned such a value into INT_MIN and the entity landed in a far-away cell.
TEST(SpatialHashTest, RefusesGeometryOutsideTheCellDomain) {
    SpatialHash sh(128.f);
    sh.clear();
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();

    // ASSERT stops at the first accepted insert: the last one would otherwise fill
    // millions of cells.
    sh.insert(1, nan, 0.f, 10.f);
    ASSERT_EQ(sh.activeCells(), 0);
    sh.insert(2, 0.f, inf, 10.f);
    ASSERT_EQ(sh.activeCells(), 0);
    sh.insert(3, 0.f, 0.f, 1.0e30f);
    ASSERT_EQ(sh.activeCells(), 0);
    sh.insert(4, 3.0e9f, 0.f, 10.f); // finite, but beyond the coordinate bound
    ASSERT_EQ(sh.activeCells(), 0);
    sh.insert(5, 0.f, 0.f, 1.0e6f); // representable, but beyond the radius bound
    ASSERT_EQ(sh.activeCells(), 0);

    sh.insert(6, 0.f, 0.f, 10.f);
    EXPECT_GT(sh.activeCells(), 0);
}

TEST(SpatialHashTest, QueryOutsideTheCellDomainFindsNothing) {
    SpatialHash sh(128.f);
    sh.clear();
    sh.insert(1, 0.f, 0.f, 12.f);
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();

    std::vector<flecs::entity_t> results;
    sh.query(nan, 0.f, 10.f, results);
    sh.query(0.f, nan, 10.f, results);
    sh.query(0.f, 0.f, nan, results);
    sh.query(0.f, 0.f, inf, results);
    sh.query(0.f, 0.f, 1.0e30f, results);
    sh.query(3.0e9f, 0.f, 10.f, results);
    sh.query(0.f, 0.f, 1.0e6f, results); // 7812 cells per side: refused, not walked
    EXPECT_TRUE(results.empty());

    sh.query(0.f, 0.f, 10.f, results);
    EXPECT_EQ(results, (std::vector<flecs::entity_t>{1}));
}

TEST(SpatialHashTest, KeepsWorkingNearTheCellDomainLimit) {
    SpatialHash sh(128.f);
    sh.clear();
    const float edge = 5.0e7f; // cell 390625 on each axis, inside the bound of 2^20
    sh.insert(1, -edge, edge, 10.f);
    sh.insert(2, edge, -edge, 10.f);
    sh.insert(3, 0.f, 0.f, 100000.f); // 781 cells of radius, inside the bound of 1024

    std::vector<flecs::entity_t> results;
    sh.query(-edge, edge, 10.f, results);
    EXPECT_EQ(results, (std::vector<flecs::entity_t>{1}));
    results.clear();
    sh.query(edge, -edge, 10.f, results);
    EXPECT_EQ(results, (std::vector<flecs::entity_t>{2}));
    results.clear();
    sh.query(50000.f, -50000.f, 10.f, results);
    EXPECT_EQ(results, (std::vector<flecs::entity_t>{3}));
}
