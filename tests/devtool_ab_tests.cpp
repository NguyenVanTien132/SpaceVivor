// Built only into spacevivor_devtool_tests, the one test target with SPACEVIVOR_DEVTOOL.
#include "gtest/gtest.h"
#include "components/collector.hpp"
#include "components/tags.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "systems/devtool_perf.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <set>
#include <utility>
#include <vector>

namespace {

struct Body {
    flecs::entity_t id;
    float x, y, radius;
};

using PairSet = std::set<std::pair<flecs::entity_t, flecs::entity_t>>;

bool Overlaps(const Body& a, const Body& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float reach = a.radius + b.radius;
    return dx * dx + dy * dy <= reach * reach;
}

void AddPair(PairSet& pairs, flecs::entity_t a, flecs::entity_t b) {
    pairs.insert({std::min(a, b), std::max(a, b)});
}

// Fixed pattern with whole-number coordinates, so a failure reproduces exactly.
std::vector<Body> Layout(int count, int origin, int spread, int maxRadius) {
    std::vector<Body> bodies;
    bodies.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        bodies.push_back({static_cast<flecs::entity_t>(i + 1), static_cast<float>(origin + (i * 137) % spread),
                          static_cast<float>(origin + (i * 89) % spread), static_cast<float>(5 + (i * 31) % maxRadius)});
    }
    return bodies;
}

PairSet ReferencePairs(const std::vector<Body>& bodies) {
    PairSet pairs;
    for (size_t i = 0; i < bodies.size(); ++i)
        for (size_t j = i + 1; j < bodies.size(); ++j)
            if (Overlaps(bodies[i], bodies[j]))
                AddPair(pairs, bodies[i].id, bodies[j].id);
    return pairs;
}

PairSet BroadPhasePairs(SpatialHash& hash, bool brute, const std::vector<Body>& bodies, size_t& candidates) {
    hash.setBruteForce(brute);
    hash.clear();
    for (const Body& b : bodies)
        hash.insert(b.id, b.x, b.y, b.radius);

    PairSet pairs;
    std::vector<flecs::entity_t> nearby;
    candidates = 0;
    for (const Body& a : bodies) {
        nearby.clear();
        hash.query(a.x, a.y, a.radius, nearby);
        candidates += nearby.size();
        for (flecs::entity_t id : nearby) {
            const Body& b = bodies[static_cast<size_t>(id - 1)];
            if (id != a.id && Overlaps(a, b))
                AddPair(pairs, a.id, id);
        }
    }
    return pairs;
}

} // namespace

TEST(BroadPhaseSwitch, HashIsTheDefaultMode) {
    SpatialHash hash(100.f);
    EXPECT_FALSE(hash.bruteForce());
    hash.clear();
    hash.insert(1, 0.f, 0.f, 5.f);
    hash.insert(2, 5000.f, 5000.f, 5.f);

    std::vector<flecs::entity_t> nearby;
    hash.query(0.f, 0.f, 5.f, nearby);
    EXPECT_EQ(nearby, std::vector<flecs::entity_t>{1});
}

TEST(BroadPhaseSwitch, BruteForceAndHashFindTheSameCollisionPairs) {
    struct Case {
        const char* name;
        int origin, spread, maxRadius;
    };
    const Case cases[] = {
        {"positive coordinates", 0, 2000, 80},
        {"negative coordinates", -3000, 2000, 80},
        {"across the origin", -1000, 2000, 80},
        {"radius larger than a cell", -500, 1500, 400},
    };

    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        const std::vector<Body> bodies = Layout(600, c.origin, c.spread, c.maxRadius);
        const PairSet expected = ReferencePairs(bodies);
        ASSERT_FALSE(expected.empty());

        SpatialHash hash(128.f);
        size_t hashCandidates = 0;
        size_t bruteCandidates = 0;
        EXPECT_EQ(BroadPhasePairs(hash, false, bodies, hashCandidates), expected);
        EXPECT_EQ(BroadPhasePairs(hash, true, bodies, bruteCandidates), expected);
        EXPECT_EQ(bruteCandidates, bodies.size() * bodies.size());
        EXPECT_LT(hashCandidates, bruteCandidates);
    }
}

TEST(BroadPhaseSwitch, BruteForceReturnsEveryInsertedEntityOnce) {
    SpatialHash hash(50.f);
    hash.setBruteForce(true);
    hash.clear();
    hash.insert(1, 0.f, 0.f, 200.f); // spans many cells
    hash.insert(2, 9000.f, -9000.f, 5.f);

    std::vector<flecs::entity_t> nearby{99}; // query() appends
    hash.query(0.f, 0.f, 1.f, nearby);
    std::sort(nearby.begin(), nearby.end());
    EXPECT_EQ(nearby, (std::vector<flecs::entity_t>{1, 2, 99}));
}

TEST(BroadPhaseSwitch, ModeChangesOnlyAtTheNextClear) {
    SpatialHash hash(100.f);
    hash.clear();
    hash.insert(1, 0.f, 0.f, 5.f);
    hash.insert(2, 5000.f, 5000.f, 5.f);

    // Mid-frame: this frame's structure stays in use.
    hash.setBruteForce(true);
    EXPECT_TRUE(hash.bruteForce());
    std::vector<flecs::entity_t> nearby;
    hash.query(0.f, 0.f, 5.f, nearby);
    EXPECT_EQ(nearby, std::vector<flecs::entity_t>{1});

    hash.clear();
    nearby.clear();
    hash.query(0.f, 0.f, 5.f, nearby);
    EXPECT_TRUE(nearby.empty());
    hash.insert(1, 0.f, 0.f, 5.f);
    hash.insert(2, 5000.f, 5000.f, 5.f);
    hash.query(0.f, 0.f, 5.f, nearby);
    EXPECT_EQ(nearby.size(), 2u);

    // Back to hash: the flat list from the brute-force frame must not leak.
    hash.setBruteForce(false);
    hash.clear();
    hash.insert(1, 0.f, 0.f, 5.f);
    nearby.clear();
    hash.query(5000.f, 5000.f, 5.f, nearby);
    EXPECT_TRUE(nearby.empty());
}

TEST(BroadPhaseSwitch, ResetClearsEntriesAndKeepsTheMode) {
    SpatialHash hash(100.f);
    hash.setBruteForce(true);
    hash.clear();
    hash.insert(1, 0.f, 0.f, 5.f);

    hash.reset(200.f);
    EXPECT_TRUE(hash.bruteForce());
    std::vector<flecs::entity_t> nearby;
    hash.query(0.f, 0.f, 5.f, nearby);
    EXPECT_TRUE(nearby.empty());

    hash.insert(2, 5000.f, 5000.f, 5.f);
    hash.query(0.f, 0.f, 5.f, nearby);
    EXPECT_EQ(nearby, std::vector<flecs::entity_t>{2});
}

namespace {

const PoolType kAllPools[] = {PoolType::Enemy,        PoolType::Bullet,      PoolType::Gem,
                              PoolType::HealthPickup, PoolType::MagnetBoost, PoolType::DamageText,
                              PoolType::Asteroid,     PoolType::Mine,        PoolType::BlackHole};

flecs::entity AcquireIn(PoolManager& pm, PoolType type, bool direct) {
    pm.setDirectMode(direct);
    return pm.acquire(type);
}

} // namespace

TEST(PoolSwitch, PoolIsTheDefaultMode) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    EXPECT_FALSE(pm.directMode());

    flecs::entity e = pm.acquire(PoolType::Gem);
    pm.release(e, PoolType::Gem);
    EXPECT_TRUE(e.is_alive());
    EXPECT_EQ(pm.available(PoolType::Gem), pm.total(PoolType::Gem));
}

TEST(PoolSwitch, DirectEntityMatchesAPooledOneInEveryPool) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    for (PoolType type : kAllPools) {
        SCOPED_TRACE(static_cast<int>(type));
        const int total = pm.total(type);
        flecs::entity pooled = AcquireIn(pm, type, false);
        flecs::entity direct = AcquireIn(pm, type, true);
        ASSERT_TRUE(pooled.is_valid());
        ASSERT_TRUE(direct.is_valid());
        EXPECT_NE(pooled.id(), direct.id());
        EXPECT_EQ(std::string(pooled.type().str().c_str()), std::string(direct.type().str().c_str()));
        EXPECT_EQ(pm.available(type), total - 2);
        EXPECT_EQ(pm.total(type), total);

        pm.release(direct, type);
        pm.release(pooled, type);
        EXPECT_FALSE(direct.is_alive());
        EXPECT_TRUE(pooled.is_alive());
        EXPECT_EQ(pm.available(type), total);
    }
}

TEST(PoolSwitch, CapacityIsSharedAcrossModes) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::MagnetBoost;
    const int total = pm.total(type);

    std::vector<flecs::entity> live;
    for (int i = 0; i < total; ++i)
        live.push_back(AcquireIn(pm, type, i % 2 == 0));
    EXPECT_EQ(pm.available(type), 0);

    EXPECT_FALSE(AcquireIn(pm, type, true).is_valid());
    EXPECT_FALSE(AcquireIn(pm, type, false).is_valid());
    EXPECT_EQ(pm.acquireFailures(), 2);

    for (flecs::entity e : live)
        pm.release(e, type);
    EXPECT_EQ(pm.available(type), total);
}

TEST(PoolSwitch, PooledEntityReturnsToTheFreeListAfterASwitch) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::Bullet;

    flecs::entity e = AcquireIn(pm, type, false);
    e.add<ActiveTag>();
    pm.setDirectMode(true);
    pm.release(e, type);

    EXPECT_TRUE(e.is_alive());
    EXPECT_FALSE(e.has<ActiveTag>());
    EXPECT_EQ(pm.available(type), pm.total(type));
    EXPECT_EQ(AcquireIn(pm, type, false).id(), e.id());
}

TEST(PoolSwitch, DirectEntityIsDestroyedAfterASwitchBack) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::Bullet;

    flecs::entity e = AcquireIn(pm, type, true);
    pm.setDirectMode(false);
    pm.release(e, type);

    EXPECT_FALSE(e.is_alive());
    EXPECT_EQ(pm.available(type), pm.total(type));
}

TEST(PoolSwitch, DoubleReleaseInOneDeferredFrameIsIgnored) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::DamageText;

    flecs::entity direct = AcquireIn(pm, type, true);
    flecs::entity pooled = AcquireIn(pm, type, false);

    world.defer_begin();
    pm.release(direct, type);
    EXPECT_TRUE(direct.is_alive()); // the destroy is still queued
    pm.release(direct, type);
    pm.release(pooled, type);
    pm.release(pooled, type);
    world.defer_end();

    EXPECT_FALSE(direct.is_alive());
    EXPECT_TRUE(pooled.is_alive());
    EXPECT_EQ(pm.available(type), pm.total(type));
}

TEST(PoolSwitch, CollectorReleaseFreesCarriedGemsOfBothOrigins) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    flecs::entity directGem = AcquireIn(pm, PoolType::Gem, true);
    flecs::entity pooledGem = AcquireIn(pm, PoolType::Gem, false);
    flecs::entity collector = AcquireIn(pm, PoolType::Enemy, true);
    collector.set<CollectorState>({false, {directGem.id(), pooledGem.id()}});

    pm.release(collector, PoolType::Enemy);

    EXPECT_FALSE(collector.is_alive());
    EXPECT_FALSE(directGem.is_alive());
    EXPECT_TRUE(pooledGem.is_alive());
    EXPECT_EQ(pm.available(PoolType::Gem), pm.total(PoolType::Gem));
    EXPECT_EQ(pm.available(PoolType::Enemy), pm.total(PoolType::Enemy));
}

TEST(PoolSwitch, ReleasingAnAlreadyDestroyedEntityIsIgnored) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);

    flecs::entity gem = AcquireIn(pm, PoolType::Gem, true);
    flecs::entity collector = AcquireIn(pm, PoolType::Enemy, true);
    collector.set<CollectorState>({false, {gem.id()}});

    pm.release(gem, PoolType::Gem);
    ASSERT_FALSE(gem.is_alive());
    pm.release(gem, PoolType::Gem);
    pm.release(collector, PoolType::Enemy); // still lists the destroyed gem

    EXPECT_EQ(pm.available(PoolType::Gem), pm.total(PoolType::Gem));
    EXPECT_EQ(pm.available(PoolType::Enemy), pm.total(PoolType::Enemy));
}

TEST(PoolSwitch, StaleHandleDoesNotTouchARecycledIndex) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::Gem;

    flecs::entity stale = AcquireIn(pm, type, true);
    pm.release(stale, type);
    flecs::entity fresh = AcquireIn(pm, type, true);
    ASSERT_EQ(static_cast<uint32_t>(stale.id()), static_cast<uint32_t>(fresh.id()));
    ASSERT_NE(stale.id(), fresh.id());

    pm.release(stale, type);

    EXPECT_TRUE(fresh.is_alive());
    EXPECT_EQ(pm.available(type), pm.total(type) - 1);
    pm.release(fresh, type);
    EXPECT_FALSE(fresh.is_alive());
    EXPECT_EQ(pm.available(type), pm.total(type));
}

TEST(PoolSwitch, RunResetReturnsEntitiesOfBothOrigins) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::Enemy;

    for (int i = 0; i < 40; ++i)
        AcquireIn(pm, type, i % 2 == 0).add<ActiveTag>();

    std::vector<flecs::entity> active;
    world.query_builder<>().with<EnemyTag>().with<ActiveTag>().build().each(
        [&](flecs::entity e) { active.push_back(e); });
    ASSERT_EQ(active.size(), 40u);
    for (flecs::entity e : active)
        pm.release(e, type);

    EXPECT_EQ(pm.available(type), pm.total(type));
    int stillActive = 0;
    world.query_builder<>().with<EnemyTag>().with<ActiveTag>().build().each([&](flecs::entity) { ++stillActive; });
    EXPECT_EQ(stillActive, 0);
}

TEST(PoolSwitch, InitForgetsDirectEntitiesOfTheOldWorld) {
    PoolManager pm;
    {
        flecs::world oldWorld;
        pm.init(oldWorld);
        AcquireIn(pm, PoolType::Gem, true);
        EXPECT_EQ(pm.available(PoolType::Gem), pm.total(PoolType::Gem) - 1);
    }
    flecs::world world;
    pm.init(world);
    EXPECT_EQ(pm.available(PoolType::Gem), pm.total(PoolType::Gem));
}

TEST(PoolSwitch, CountsStayCorrectThroughRepeatedSwitches) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::DamageText;
    const int total = pm.total(type);

    std::vector<flecs::entity> live;
    uint32_t rng = 12345u;
    for (int step = 0; step < 5000; ++step) {
        rng = rng * 1664525u + 1013904223u;
        if (step % 17 == 0)
            pm.setDirectMode(!pm.directMode());

        const bool wantAcquire = ((rng >> 16) & 3u) != 0u && static_cast<int>(live.size()) < total;
        if (wantAcquire || live.empty()) {
            flecs::entity e = pm.acquire(type);
            ASSERT_TRUE(e.is_valid());
            live.push_back(e);
        } else {
            const size_t pick = (rng >> 8) % live.size();
            pm.release(live[pick], type);
            pm.release(live[pick], type); // a repeat must never change the count
            live[pick] = live.back();
            live.pop_back();
        }
        ASSERT_EQ(pm.available(type), total - static_cast<int>(live.size()));
    }
    for (flecs::entity e : live) {
        ASSERT_TRUE(e.is_alive());
        pm.release(e, type);
    }
    EXPECT_EQ(pm.available(type), total);
    EXPECT_EQ(pm.acquireFailures(), 0);
}

TEST(HashMetrics, TotalGrowsWhenAStepCompletes) {
    SpatialHash hash(100.f);
    hash.clear();
    hash.insert(1, 10.f, 10.f, 5.f);
    hash.insert(2, 20.f, 20.f, 5.f);
    std::vector<flecs::entity_t> nearby;
    hash.query(15.f, 15.f, 5.f, nearby);
    hash.query(15.f, 15.f, 5.f, nearby);
    EXPECT_EQ(hash.candidatesTotal(), 0u); // the step is still running

    hash.clear();
    EXPECT_EQ(hash.candidatesTotal(), 4u);
    hash.clear(); // a step without queries, such as a hit-stop, adds nothing
    EXPECT_EQ(hash.candidatesTotal(), 4u);
    hash.insert(1, 10.f, 10.f, 5.f);
    hash.query(10.f, 10.f, 5.f, nearby);
    hash.clear();
    EXPECT_EQ(hash.candidatesTotal(), 5u);
}

TEST(HashMetrics, BruteForceCountsEveryEntityPerQuery) {
    SpatialHash hash(100.f);
    hash.setBruteForce(true);
    hash.clear();
    for (flecs::entity_t id = 1; id <= 5; ++id)
        hash.insert(id, static_cast<float>(id) * 1000.f, 0.f, 5.f);
    std::vector<flecs::entity_t> nearby;
    hash.query(0.f, 0.f, 1.f, nearby);
    hash.query(0.f, 0.f, 1.f, nearby);

    hash.clear();
    EXPECT_EQ(hash.candidatesTotal(), 10u);
}

TEST(HashMetrics, CellStatsCountDistinctCellsNotBuckets) {
    SpatialHash hash(10.f);
    hash.clear();
    // More cells than the 2048 buckets, so counting buckets cannot reach this number.
    for (int i = 0; i < 5000; ++i)
        hash.insert(static_cast<flecs::entity_t>(i + 1), i * 10.f + 5.f, 5.f, 1.f);

    const SpatialHash::CellStats stats = hash.cellStats();
    EXPECT_EQ(stats.activeCells, 5000);
    EXPECT_EQ(stats.maxEntities, 1);
}

TEST(HashMetrics, CellStatsFindTheFullestCell) {
    SpatialHash hash(100.f);
    hash.clear();
    for (flecs::entity_t id = 1; id <= 7; ++id)
        hash.insert(id, 50.f, 50.f, 1.f);
    hash.insert(8, -50.f, 50.f, 1.f);

    const SpatialHash::CellStats stats = hash.cellStats();
    EXPECT_EQ(stats.activeCells, 2);
    EXPECT_EQ(stats.maxEntities, 7);
}

TEST(HashMetrics, BruteForceHasNoCells) {
    SpatialHash hash(100.f);
    hash.setBruteForce(true);
    hash.clear();
    hash.insert(1, 50.f, 50.f, 1.f);

    const SpatialHash::CellStats stats = hash.cellStats();
    EXPECT_EQ(stats.activeCells, 0);
    EXPECT_EQ(stats.maxEntities, 0);
}

TEST(HashGrid, CellCountsListEveryOccupiedCell) {
    SpatialHash hash(100.f);
    hash.clear();
    hash.insert(1, 50.f, 50.f, 1.f);
    hash.insert(2, 60.f, 40.f, 1.f);
    hash.insert(3, -50.f, 150.f, 1.f);
    hash.insert(4, 99.f, 50.f, 10.f); // overlaps cells (0, 0) and (1, 0)

    std::vector<SpatialHash::CellCount> cells;
    hash.cellCounts(cells);
    std::sort(cells.begin(), cells.end(), [](const SpatialHash::CellCount& a, const SpatialHash::CellCount& b) {
        return a.cx != b.cx ? a.cx < b.cx : a.cy < b.cy;
    });
    ASSERT_EQ(cells.size(), 3u);
    EXPECT_EQ(cells[0].cx, -1);
    EXPECT_EQ(cells[0].cy, 1);
    EXPECT_EQ(cells[0].count, 1);
    EXPECT_EQ(cells[1].cx, 0);
    EXPECT_EQ(cells[1].cy, 0);
    EXPECT_EQ(cells[1].count, 3);
    EXPECT_EQ(cells[2].cx, 1);
    EXPECT_EQ(cells[2].cy, 0);
    EXPECT_EQ(cells[2].count, 1);
}

TEST(HashGrid, BruteForceHasNoCellCounts) {
    SpatialHash hash(100.f);
    hash.setBruteForce(true);
    hash.clear();
    hash.insert(1, 50.f, 50.f, 1.f);

    std::vector<SpatialHash::CellCount> cells{{0, 0, 1}};
    hash.cellCounts(cells);
    EXPECT_TRUE(cells.empty());
}

TEST(HashGrid, OverlayQueryIsLeftOutOfTheCounter) {
    SpatialHash hash(100.f);
    hash.clear();
    hash.insert(1, 10.f, 10.f, 5.f);
    hash.insert(2, 20.f, 20.f, 5.f);
    std::vector<flecs::entity_t> nearby;
    hash.queryUncounted(15.f, 15.f, 5.f, nearby);
    EXPECT_EQ(nearby.size(), 2u);
    hash.query(15.f, 15.f, 5.f, nearby);

    hash.clear();
    EXPECT_EQ(hash.candidatesTotal(), 2u);
}

TEST(HashMetrics, ResetDropsTheUnfinishedStepOnly) {
    SpatialHash hash(100.f);
    hash.clear();
    hash.insert(1, 50.f, 50.f, 1.f);
    std::vector<flecs::entity_t> nearby;
    hash.query(50.f, 50.f, 1.f, nearby);
    hash.clear();
    ASSERT_EQ(hash.candidatesTotal(), 1u);

    hash.insert(1, 50.f, 50.f, 1.f);
    hash.query(50.f, 50.f, 1.f, nearby);
    hash.reset(100.f);
    EXPECT_EQ(hash.candidatesTotal(), 1u);
    hash.clear();
    EXPECT_EQ(hash.candidatesTotal(), 1u);
}

TEST(PoolMetrics, CountsOnlyDirectCreatesAndDestroys) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::Bullet;

    flecs::entity pooled = AcquireIn(pm, type, false);
    pm.release(pooled, type);
    EXPECT_EQ(pm.directCreated(), 0u);
    EXPECT_EQ(pm.directDestroyed(), 0u);

    flecs::entity first = AcquireIn(pm, type, true);
    flecs::entity second = AcquireIn(pm, type, true);
    AcquireIn(pm, type, true);
    pm.release(first, type);
    pm.release(second, type);
    EXPECT_EQ(pm.directCreated(), 3u);
    EXPECT_EQ(pm.directDestroyed(), 2u);
}

TEST(PoolMetrics, RepeatedReleaseCountsOnce) {
    flecs::world world;
    PoolManager pm;
    pm.init(world);
    const PoolType type = PoolType::Bullet;

    flecs::entity e = AcquireIn(pm, type, true);
    world.defer_begin();
    pm.release(e, type);
    pm.release(e, type);
    world.defer_end();
    pm.release(e, type);
    EXPECT_EQ(pm.directDestroyed(), 1u);
}

namespace {

void Spin(std::chrono::microseconds duration) {
    const auto until = std::chrono::steady_clock::now() + duration;
    while (std::chrono::steady_clock::now() < until) {
    }
}

void AddSpinSystem(flecs::world& world, const char* name, flecs::entity phase, std::chrono::microseconds cost) {
    world.system(name).kind(phase).run([cost](flecs::iter&) { Spin(cost); });
}

const SystemTimeRow* FindRow(const SystemTimeSampler& sampler, const std::string& name) {
    for (const SystemTimeRow& row : sampler.rows())
        if (row.name == name)
            return &row;
    return nullptr;
}

} // namespace

TEST(SystemTimes, RanksSystemsByCostPerStep) {
    flecs::world world;
    const flecs::entity phase = world.entity("PhaseTest").add(flecs::Phase).depends_on(flecs::OnUpdate);
    AddSpinSystem(world, "Fast", phase, std::chrono::microseconds(300));
    // Wide gap: one preempted time slice (about 16 ms) on the fast system must not flip the ranking.
    AddSpinSystem(world, "Slow", phase, std::chrono::microseconds(20000));

    SystemTimeSampler sampler;
    sampler.setActive(world, true);
    for (int i = 0; i < 4; ++i)
        world.progress();
    sampler.sample(world);

    ASSERT_GE(sampler.rows().size(), 2u);
    EXPECT_EQ(sampler.rows()[0].name, "Slow");
    EXPECT_EQ(sampler.rows()[1].name, "Fast");
    EXPECT_GE(sampler.rows()[0].msPerStep, 19.9f);
    EXPECT_LT(sampler.rows()[0].msPerStep, 60.f); // the total of 4 steps would be at least 80
}

TEST(SystemTimes, KeepsTheLastRowsWithoutNewSteps) {
    flecs::world world;
    const flecs::entity phase = world.entity("PhaseTest").add(flecs::Phase).depends_on(flecs::OnUpdate);
    AddSpinSystem(world, "Slow", phase, std::chrono::microseconds(500));

    SystemTimeSampler sampler;
    sampler.setActive(world, true);
    world.progress();
    sampler.sample(world);
    const SystemTimeRow* row = FindRow(sampler, "Slow");
    ASSERT_NE(row, nullptr);
    const float before = row->msPerStep;

    sampler.sample(world);
    row = FindRow(sampler, "Slow");
    ASSERT_NE(row, nullptr);
    EXPECT_FLOAT_EQ(row->msPerStep, before);
}

TEST(SystemTimes, CollisionTotalCoversHashCrowdAndBulletHits) {
    flecs::world world;
    const flecs::entity collision = world.entity("PhaseCollision").add(flecs::Phase).depends_on(flecs::OnUpdate);
    const flecs::entity combat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(collision);
    const std::chrono::microseconds cost(400);
    AddSpinSystem(world, "EnemyCrowdSeparation", collision, cost);
    world.system().kind(collision).run([cost](flecs::iter&) { Spin(cost); }); // a system registered without a name
    AddSpinSystem(world, "SpawnDirectorSystem", collision, cost);
    AddSpinSystem(world, "BulletHitSystem", combat, cost);
    AddSpinSystem(world, "CombatSystem", combat, cost);

    SystemTimeSampler sampler;
    sampler.setActive(world, true);
    world.progress();
    sampler.sample(world);

    float expected = 0.f;
    for (const char* name : {"EnemyCrowdSeparation", "PhaseCollision (unnamed)", "BulletHitSystem"}) {
        SCOPED_TRACE(name);
        const SystemTimeRow* row = FindRow(sampler, name);
        ASSERT_NE(row, nullptr);
        EXPECT_TRUE(row->collision);
        expected += row->msPerStep;
    }
    for (const char* name : {"SpawnDirectorSystem", "CombatSystem"}) {
        SCOPED_TRACE(name);
        const SystemTimeRow* row = FindRow(sampler, name);
        ASSERT_NE(row, nullptr);
        EXPECT_FALSE(row->collision);
    }
    EXPECT_NEAR(sampler.collisionMs(), expected, 1e-3f);
}

TEST(SystemTimes, FlecsTimersRunOnlyWhileActive) {
    flecs::world world;
    const flecs::entity phase = world.entity("PhaseTest").add(flecs::Phase).depends_on(flecs::OnUpdate);
    const flecs::entity slow =
        world.system("Slow").kind(phase).run([](flecs::iter&) { Spin(std::chrono::microseconds(500)); });

    SystemTimeSampler sampler;
    world.progress();
    sampler.sample(world);
    EXPECT_TRUE(sampler.rows().empty());
    EXPECT_EQ(ecs_system_get(world, slow)->time_spent, 0.f);

    sampler.setActive(world, true);
    world.progress();
    EXPECT_GT(ecs_system_get(world, slow)->time_spent, 0.f);

    sampler.setActive(world, false);
    const float frozen = ecs_system_get(world, slow)->time_spent;
    world.progress();
    EXPECT_EQ(ecs_system_get(world, slow)->time_spent, frozen);
}

TEST(SystemTimes, ReactivationDropsTimeFromTheEarlierSession) {
    flecs::world world;
    const flecs::entity phase = world.entity("PhaseTest").add(flecs::Phase).depends_on(flecs::OnUpdate);
    AddSpinSystem(world, "Slow", phase, std::chrono::microseconds(3000));

    SystemTimeSampler sampler;
    sampler.setActive(world, true);
    for (int i = 0; i < 4; ++i)
        world.progress();
    sampler.setActive(world, false);
    sampler.setActive(world, true);
    world.progress();
    sampler.sample(world);

    const SystemTimeRow* row = FindRow(sampler, "Slow");
    ASSERT_NE(row, nullptr);
    EXPECT_GE(row->msPerStep, 2.9f);
    EXPECT_LT(row->msPerStep, 9.f); // the old session would add at least 12 ms
}
