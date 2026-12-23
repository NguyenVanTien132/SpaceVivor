#pragma once
#include "components/boss_abilities.hpp"
#include "components/special_enemies.hpp"

// Exercises the production director, transaction, placement and entity pool.
// Private access only establishes adversarial starting states, never a mock policy.
inline int RunDirectorRegressions() {
    gDataRegistry.loadAll("data/");
    if (!gDataRegistry.isLoaded())
        throw std::runtime_error("regression data not loaded");
    int checks = 0;
    auto require = [&](bool ok, const char* message) {
        ++checks;
        if (!ok)
            throw std::runtime_error(message);
    };
    auto init = [&](flecs::world& world, uint64_t seed = 41) {
        gPoolManager.init(world);
        ResetUpgradeBonuses();
        gBossIncoming = {};
        gCameraState.baseWidth = 1920;
        gCameraState.baseHeight = 1080;
        gCameraState.camera.zoom = 1;
        gSpawnDirector.init(&world, gDataRegistry.getEnvironmentDNA(), &gDataRegistry, &gCameraState, &gBossIncoming,
                            seed);
        SpawnDirectorProbeAccess::noBoss(gSpawnDirector);
    };
    auto step = [&](float dt = 1.f / 60.f, int count = 0) {
        gSpawnDirector.tick(dt, 0, 0, 0, 0, count, 0, 0, 0);
    };
    {
        flecs::world world;
        init(world);
        SpawnDirectorProbeAccess::pending(gSpawnDirector, "carrier", 5);
        for (int i = 0; i < 600 && !gSpawnDirector.diagnostics().spawned; ++i) {
            step();
            if (!gSpawnDirector.diagnostics().spawned)
                require(gSpawnDirector.diagnostics().pendingId == "carrier",
                        "expensive card was rerolled while saving");
        }
        require(gSpawnDirector.diagnostics().spawned == 1, "retained carrier never funded");
        require(gSpawnDirector.diagnostics().selected == 0, "saving made additional draws");
        require(gSpawnDirector.diagnostics().budget < 1.f, "carrier price not charged");
    }
    {
        flecs::world world;
        init(world);
        SpawnDirectorProbeAccess::pending(gSpawnDirector, "toxic", 7, 8.f);
        for (int i = 0; i < 3600; ++i)
            step(1.f / 60.f, 9999);
        require(gSpawnDirector.diagnostics().spawned == 0, "crowd cap bypassed");
        require(std::abs(gSpawnDirector.diagnostics().budget - 8.f) < .001f, "blocked director banked debt");
        step();
        require(gSpawnDirector.diagnostics().spawned == 1, "ready purchase not released");
        for (int i = 0; i < 5; ++i)
            step();
        require(gSpawnDirector.diagnostics().spawned == 1, "cap release produced catch-up burst");
    }
    {
        flecs::world world;
        init(world);
        std::vector<flecs::entity> held;
        while (gPoolManager.available(PoolType::Enemy))
            held.push_back(gPoolManager.acquire(PoolType::Enemy));
        SpawnDirectorProbeAccess::pending(gSpawnDirector, "carrier", 5, 6.f);
        step();
        require(gSpawnDirector.diagnostics().wait == DirectorWait::Pool, "pool failure not reported");
        require(gSpawnDirector.diagnostics().pendingId == "carrier", "pool failure canceled card");
        require(gSpawnDirector.diagnostics().budget >= 6.f, "pool failure spent budget");
        gPoolManager.release(held.back(), PoolType::Enemy);
        held.pop_back();
        for (int i = 0; i < 30 && !gSpawnDirector.diagnostics().spawned; ++i)
            step();
        require(gSpawnDirector.diagnostics().spawned == 1, "pool retry failed");
    }
    {
        flecs::world world;
        init(world);
        { // Mechanics test: pin the pressure thresholds so it does not depend on balance values.
            auto dna = gDataRegistry.getEnvironmentDNA();
            dna.pressureHigh = 10.f;
            dna.pressureLow = 5.f;
            gSpawnDirector.init(&world, dna, &gDataRegistry, &gCameraState, &gBossIncoming, 41);
            SpawnDirectorProbeAccess::noBoss(gSpawnDirector);
        }
        auto& hazards = world.ensure<SpecialEnemyWorld>();
        hazards.trails.push_back({-20, 0, 20, 0, 20, .3f, 10.f, .25f, 12.f, .8f});
        hazards.bombs.push_back({50, 0, .8f, .9f, 96.f, 60.f});
        step();
        require(gSpawnDirector.diagnostics().pressure >= 10.f, "orphan hazards absent from pressure");
        for (int i = 0; i < 240; ++i)
            step();
        require(gSpawnDirector.diagnostics().wait == DirectorWait::Pressure,
                "persistent hazards did not gate admission");
        hazards.trails.clear();
        hazards.bombs.clear();
        const auto count = gSpawnDirector.diagnostics().spawned;
        for (int i = 0; i < 360; ++i)
            step();
        require(gSpawnDirector.diagnostics().spawned > count, "pressure/rest gate never recovered");
    }
    {
        flecs::world world;
        init(world);
        SpawnDirectorProbeAccess::pending(gSpawnDirector, "carrier", 5, 6.f);
        gSpawnDirector.tick(1.f / 60.f, 0, 0, 1000000, 0, 0, 0, 0, 0);
        require(gSpawnDirector.diagnostics().wait == DirectorWait::Placement, "unsafe placement accepted");
        require(gSpawnDirector.diagnostics().pendingId == "carrier" && gSpawnDirector.diagnostics().budget >= 6.f,
                "failed placement lost transaction");
        const auto generation = gDataRegistry.generation();
        gDataRegistry.loadAll("data/");
        require(gDataRegistry.generation() > generation, "valid registry did not publish generation");
        for (int i = 0; i < 30 && !gSpawnDirector.diagnostics().spawned; ++i)
            step();
        require(gSpawnDirector.diagnostics().spawned == 1 && gSpawnDirector.diagnostics().lastSpawnedId == "carrier",
                "hot reload or retry replaced pending purchase");
    }
    {
        flecs::world world;
        init(world);
        MineHazard mine;
        mine.owner = HazardOwner::Player;
        world.entity()
            .add<ActiveTag>()
            .add<HazardTag>()
            .set<TransformComponent>({0, 0})
            .set<HitboxComponent>({20})
            .set<MineHazard>(mine);
        step();
        require(gSpawnDirector.diagnostics().pressure == 0.f, "friendly mines suppressed enemy admission");
    }
    {
        flecs::world world;
        init(world);
        SpawnDirectorProbeAccess::bossDue(gSpawnDirector);
        step();
        int bosses = 0;
        world.query_builder<>().with<BossTag>().with<ActiveTag>().build().each([&](flecs::entity) { ++bosses; });
        require(bosses == 1, "due boss did not spawn");
        const float remaining = SpawnDirectorProbeAccess::bossRemaining(gSpawnDirector);
        for (int i = 0; i < 36000; ++i)
            step();
        require(gSpawnDirector.threatLevel() > 10, "long boss stopped threat progression");
        require(gSpawnDirector.diagnostics().spawned > 30, "long boss stopped ordinary purchasing");
        require(std::abs(SpawnDirectorProbeAccess::bossRemaining(gSpawnDirector) - remaining) < .001f,
                "boss clock ran during boss");
        std::vector<flecs::entity> bossEntities;
        world.query_builder<>().with<BossTag>().with<ActiveTag>().build().each(
            [&](flecs::entity e) { bossEntities.push_back(e); });
        for (flecs::entity e : bossEntities)
            e.destruct();
        for (int i = 0; i < 240; ++i)
            step();
        require(std::abs(SpawnDirectorProbeAccess::bossRemaining(gSpawnDirector) - remaining) < .001f,
                "boss recovery skipped");
        for (int i = 0; i < 120; ++i)
            step();
        require(SpawnDirectorProbeAccess::bossRemaining(gSpawnDirector) < remaining, "boss clock never resumed");
    }
    { // Mutation field: regular spawns mutate while a carrying boss lives; special mechanics never do.
        flecs::world world;
        init(world, 77);
        BossAbilitySet field;
        field.hasMutationField = true;
        field.mutationChanceBase = 1.f;
        field.mutationChanceMax = 1.f;
        field.mutationChanceRamp = 0.f;
        field.mutationMaxConcurrentRanged = 3;
        field.mutationRangedMinThreat = 1;
        world.entity()
            .add<EnemyTag>()
            .add<BossTag>()
            .add<ActiveTag>()
            .set<TransformComponent>({0, 0})
            .set<HPComponent>({1e9f, 1e9f})
            .set<BossAbilitySet>(field);
        SpawnDirectorProbeAccess::pending(gSpawnDirector, "mimic", 12);
        for (int i = 0; i < 3600; ++i)
            step();
        int plain = 0, plainMutated = 0, ranged = 0, specialMutated = 0;
        world.query_builder<const EnemyMutationState>()
            .with<EnemyTag>()
            .with<ActiveTag>()
            .without<BossTag>()
            .build()
            .each([&](flecs::entity e, const EnemyMutationState& state) {
                if (e.has<SpecialEnemyState>()) {
                    if (state.appliedMutations > 0)
                        ++specialMutated;
                } else {
                    ++plain;
                    if (state.appliedMutations > 0)
                        ++plainMutated;
                }
                if (state.grantedRanged)
                    ++ranged;
            });
        require(plain > 20, "mutation field regression spawned too few enemies");
        require(plainMutated == plain, "field at full chance left regular enemies unmutated");
        require(specialMutated == 0, "special mechanic enemy was mutated");
        require(ranged <= 3, "ranged mutation cap exceeded");
    }
    { // Per-archetype HP growth: fodder takes only its share of the threat-level multiplier.
        flecs::world world;
        init(world, 91);
        SpawnDirectorProbeAccess::pending(gSpawnDirector, "mimic", 30, 6.f);
        for (int i = 0; i < 30 && !gSpawnDirector.diagnostics().spawned; ++i)
            step();
        require(gSpawnDirector.diagnostics().spawned == 1, "mimic never spawned for the hp_scale check");
        const auto& d = gDataRegistry.getEnemy("mimic");
        const float mult = ComputeEnemyHpMultiplier(gDataRegistry.getEnvironmentDNA().scaling, 29);
        const float expected = d.hp * (1.f + (mult - 1.f) * d.hpScale);
        float hp = -1.f;
        world.query_builder<const HPComponent>().with<EnemyTag>().with<ActiveTag>().build().each(
            [&](const HPComponent& h) { hp = h.max; });
        require(std::abs(hp - expected) < .01f, "spawn ignored the archetype hp_scale");
        require(d.hpScale < 1.f && hp < d.hp * mult, "mimic was not exempted from the full HP growth");
    }
    {
        flecs::world world;
        init(world);
        SpecialEnemyState s;
        s.tuning = gDataRegistry.getEnemy("bomber").mechanic;
        s.armed = true;
        s.anchorX = 10000.f;
        auto bomb = world.entity()
                        .add<ActiveTag>()
                        .add<EnemyTag>()
                        .set<TransformComponent>({10000, 0})
                        .set<SpecialEnemyState>(s);
        s = {};
        s.tuning = gDataRegistry.getEnemy("toxic").mechanic;
        s.initialized = true;
        s.lastX = 10000;
        auto toxic = world.entity()
                         .add<ActiveTag>()
                         .add<EnemyTag>()
                         .set<TransformComponent>({10000, 0})
                         .set<SpecialEnemyState>(s);
        auto rock = world.entity().add<ActiveTag>().set<TransformComponent>({10050, 0}).set<AsteroidHazard>({});
        s = {};
        s.tuning = gDataRegistry.getEnemy("carrier").mechanic;
        s.initialized = true;
        s.carrying = true;
        s.rock = rock.id();
        auto carrier = world.entity()
                           .add<ActiveTag>()
                           .add<EnemyTag>()
                           .set<TransformComponent>({10000, 0})
                           .set<SpecialEnemyState>(s);
        rock.get_mut<AsteroidHazard>().carrierId = carrier.id();
        SpawnDirectorProbeAccess::reposition(gSpawnDirector);
        require(bomb.get<TransformComponent>().x == 10000.f, "armed bomber moved");
        require(toxic.get<TransformComponent>().x == toxic.get<SpecialEnemyState>().lastX,
                "relocation would stretch poison");
        require(std::abs((rock.get<TransformComponent>().x - carrier.get<TransformComponent>().x) - 50.f) < .01f,
                "carrier lost attached rock on relocation");
        gSpawnDirector.init(&world, gDataRegistry.getEnvironmentDNA(), &gDataRegistry, &gCameraState, &gBossIncoming,
                            41);
        require(gSpawnDirector.diagnostics().pendingId.empty() && gSpawnDirector.diagnostics().spawned == 0,
                "restart kept transaction");
    }
    std::vector<std::vector<std::string>> draws;
    for (int hz : {30, 60, 120}) {
        flecs::world world;
        init(world, 73);
        SpawnDirectorProbeAccess::pending(gSpawnDirector, "mimic", 7);
        std::vector<std::string> sequence;
        uint64_t selected = 0;
        for (int i = 0; i < hz * 120; ++i) {
            step(1.f / hz);
            const auto& d = gSpawnDirector.diagnostics();
            if (d.selected != selected) {
                sequence.push_back(d.lastSelectedId);
                selected = d.selected;
            }
        }
        require(sequence.size() > 30, "too few draws in cadence test");
        draws.push_back(sequence);
    }
    for (int i = 0; i < 30; ++i)
        require(draws[0][i] == draws[1][i] && draws[1][i] == draws[2][i], "seeded selection changed with frame rate");
    const auto low = std::min({draws[0].size(), draws[1].size(), draws[2].size()});
    const auto high = std::max({draws[0].size(), draws[1].size(), draws[2].size()});
    // Denser crowds buy more units over the same 120 s, so the allowed spread scales with the count.
    std::cout << "draws_30_60_120=" << draws[0].size() << "," << draws[1].size() << "," << draws[2].size() << "\n";
    require(high - low <= std::max<size_t>(8, high / 25), "purchasing rate excessively dependent on frame rate");
    std::cout << "DIRECTOR_REGRESSIONS_PASS checks=" << checks << " draws_30_60_120=" << draws[0].size() << ","
              << draws[1].size() << "," << draws[2].size() << "\n";
    return 0;
}
