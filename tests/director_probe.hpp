#pragma once
struct SpawnDirectorProbeAccess {
    static float budget(const SpawnDirector& d) { return d.budget_; }
    static float overtime(const SpawnDirector&) { return 0.f; }
    static float cap(const SpawnDirector& d) { return d.dna_.scaling.budgetCap; }
    static void pending(SpawnDirector& d, const char* id, int level, float money = 0.f) {
        d.levelIdx_ = level - 1;
        d.levelTimer_ = 0.f;
        d.pending_ = {id, 1.f, gDataRegistry.getEnemy(id).spawnCost};
        d.budget_ = money;
        d.spawnRemaining_ = 0.f;
    }
    static void noBoss(SpawnDirector& d) {
        d.bossRemaining_ = 100000.f;
        d.dna_.buildSeconds = 100000.f;
    }
    static void bossDue(SpawnDirector& d) { d.bossRemaining_ = .001f; }
    static float bossRemaining(const SpawnDirector& d) { return d.bossRemaining_; }
    static void reposition(SpawnDirector& d) { d.repositionFarEnemies(); }
};
// Read-only diagnostic of the real SpawnDirector. Lifetimes are explicit fixtures;
// this isolates purchasing from combat/AI and does not load or write a save.
inline int RunDirectorProbeBatch(int argc, char** argv) {
    if (argc < 4)
        throw std::runtime_error("--director-probe specs.json output.json [data/]");
    Json specs;
    {
        std::ifstream f(argv[2]);
        f >> specs;
    }
    gDataRegistry.loadAll(argc > 4 ? argv[4] : "data/");
    if (!gDataRegistry.isLoaded())
        throw std::runtime_error("director probe: data load failed");
    Json results = Json::array();
    bool missing = false;
    for (const auto& spec : specs) {
        const uint64_t seed = spec.value("seed", 1);
        const float seconds = spec.value("seconds", 600.f), dt = spec.value("dt", 1.f / 60.f);
        const float lifetime = spec.value("enemy_lifetime", 2.f), bossLifetime = spec.value("boss_lifetime", 20.f);
        if (!seed || dt <= 0 || seconds <= 0 || seconds > 3600 || lifetime < 0 || bossLifetime < 0)
            throw std::runtime_error("invalid director probe inputs");
        flecs::world world;
        gPoolManager.init(world);
        ResetUpgradeBonuses();
        gCameraState.baseWidth = 1920;
        gCameraState.baseHeight = 1080;
        gCameraState.camera.zoom = 1;
        gCameraState.camera.target = {0, 0};
        gBossIncoming = {};
        gSpawnDirector.init(&world, gDataRegistry.getEnvironmentDNA(), &gDataRegistry, &gCameraState, &gBossIncoming,
                            seed);
        auto enemies = world.query_builder<>().with<EnemyTag>().with<ActiveTag>().build();
        auto player =
            world.entity().add<PlayerTag>().add<ActiveTag>().set<TransformComponent>({0, 0}).set<PlayerWeapons>({});
        std::map<uint64_t, std::pair<float, std::string>> alive;
        std::map<int, Json> levels;
        std::map<std::string, int> counts;
        std::map<std::string, float> first;
        for (const auto& [id, data] : gDataRegistry.getAllEnemies())
            if (id != "collector" && id != "boss")
                counts[id] = 0;
        float elapsed = 0;
        int frames = 0, peak = 0;
        double cpuMs = 0;
        int cappedFrames = 0, maxBornInTick = 0;
        std::map<int, int> budgetHistogram;
        float maxBudget = 0, maxOvertime = 0, lastRegularSpawn = 0;
        Json burstEvents = Json::array(), maxBudgetAtPurchase = Json::object();
        Json affordableFrames = Json::object(), eligibleFrames = Json::object();
        while (elapsed < seconds) {
            std::vector<flecs::entity> expired;
            enemies.each([&](flecs::entity e) {
                auto it = alive.find(e.id());
                if (it != alive.end() && elapsed - it->second.first >= (e.has<BossTag>() ? bossLifetime : lifetime))
                    expired.push_back(e);
            });
            for (auto e : expired) {
                alive.erase(e.id());
                if (e.has<BossTag>())
                    e.destruct();
                else
                    gPoolManager.release(e, PoolType::Enemy);
            }
            const auto start = std::chrono::steady_clock::now();
            const int currentCap =
                ComputeEnemyCap(gDataRegistry.getEnvironmentDNA().scaling, gSpawnDirector.threatLevel() - 1);
            if (int(enemies.count()) >= currentCap)
                ++cappedFrames;
            gSpawnDirector.tick(dt, 0, 0, 0, 0, int(enemies.count()), 0, 0, 0);
            cpuMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            const int level = gSpawnDirector.threatLevel();
            const float budget = SpawnDirectorProbeAccess::budget(gSpawnDirector);
            const float overtime = SpawnDirectorProbeAccess::overtime(gSpawnDirector);
            maxBudget = std::max(maxBudget, budget);
            maxOvertime = std::max(maxOvertime, overtime);
            ++budgetHistogram[static_cast<int>(budget)];
            for (const char* id : {"carrier", "toxic", "bomber"}) {
                const auto& ed = gDataRegistry.getEnemy(id);
                if (level < ed.unlockLevel)
                    continue;
                eligibleFrames[id] = eligibleFrames.value(id, 0) + 1;
                const float cost = static_cast<float>(ed.spawnCost);
                if (budget >= cost)
                    affordableFrames[id] = affordableFrames.value(id, 0) + 1;
            }
            if (!levels.count(level))
                levels[level] = {{"level", level}, {"start_s", elapsed}, {"counts", Json::object()}};
            int bornInTick = 0;
            float spentInTick = 0;
            enemies.each([&](flecs::entity e) {
                if (alive.count(e.id()))
                    return;
                const auto* sprite = e.try_get<SpriteComponent>();
                std::string id = "boss";
                if (!e.has<BossTag>()) {
                    if (!sprite)
                        throw std::runtime_error("spawn without sprite");
                    switch (static_cast<SpriteType>(sprite->type)) {
                    case SpriteType::Mimic:
                        id = "mimic";
                        break;
                    case SpriteType::Beta:
                        id = "beta";
                        break;
                    case SpriteType::Hollow:
                        id = "hollow";
                        break;
                    case SpriteType::Gamma:
                        id = "gamma";
                        break;
                    case SpriteType::Carrier:
                        id = "carrier";
                        break;
                    case SpriteType::Toxic:
                        id = "toxic";
                        break;
                    case SpriteType::Bomber:
                        id = "bomber";
                        break;
                    case SpriteType::Sonic:
                        id = "sonic";
                        break;
                    default:
                        throw std::runtime_error("unknown spawned archetype");
                    }
                }
                alive[e.id()] = {elapsed, id};
                ++counts[id];
                if (!first.count(id))
                    first[id] = elapsed;
                if (id != "boss") {
                    ++bornInTick;
                    lastRegularSpawn = elapsed;
                    spentInTick += gDataRegistry.getEnemy(id).spawnCost;
                }
                auto& c = levels[level]["counts"];
                c[id] = c.value(id, 0) + 1;
            });
            maxBornInTick = std::max(maxBornInTick, bornInTick);
            if (bornInTick >= 8)
                burstEvents.push_back({{"s", elapsed}, {"level", level}, {"count", bornInTick}});
            for (const char* id : {"carrier", "toxic", "bomber"})
                if (level >= gDataRegistry.getEnemy(id).unlockLevel)
                    maxBudgetAtPurchase[id] = std::max(maxBudgetAtPurchase.value(id, 0.f), budget + spentInTick);
            peak = std::max(peak, int(enemies.count()));
            elapsed += dt;
            ++frames;
        }
        Json rows = Json::array();
        for (const auto& [level, row] : levels)
            rows.push_back(row);
        bool absent = false;
        for (const char* id : {"carrier", "toxic"})
            absent = absent || (eligibleFrames.value(id, 0) * dt >= 60.f && counts[id] == 0);
        missing = missing || absent;
        Json result = {{"spec", spec},
                       {"counts", counts},
                       {"first_s", first},
                       {"levels", rows},
                       {"final_level", gSpawnDirector.threatLevel()},
                       {"peak_active", peak},
                       {"pool_failures", gPoolManager.acquireFailures()},
                       {"missing_new_type", absent},
                       {"cpu_ms_per_director_tick", cpuMs / std::max(1, frames)},
                       {"budget_histogram", budgetHistogram},
                       {"max_budget_after_tick", maxBudget},
                       {"max_overtime", maxOvertime},
                       {"budget_cap", SpawnDirectorProbeAccess::cap(gSpawnDirector)},
                       {"capped_frames", cappedFrames},
                       {"frames", frames},
                       {"eligible_frames", eligibleFrames},
                       {"affordable_after_tick_frames", affordableFrames},
                       {"max_spawned_in_tick", maxBornInTick},
                       {"burst_events", burstEvents},
                       {"last_regular_spawn_s", lastRegularSpawn},
                       {"max_budget_at_purchase_after_unlock", maxBudgetAtPurchase},
                       {"selected", gSpawnDirector.diagnostics().selected},
                       {"spawned", gSpawnDirector.diagnostics().spawned},
                       {"canceled", gSpawnDirector.diagnostics().canceled},
                       {"pending", gSpawnDirector.diagnostics().pendingId},
                       {"wait", static_cast<int>(gSpawnDirector.diagnostics().wait)}};
        results.push_back(result);
        std::cout << "DIRECTOR_PROBE seed=" << seed << " ttl=" << lifetime << " level=" << gSpawnDirector.threatLevel()
                  << " bomber=" << counts["bomber"] << " carrier=" << counts["carrier"] << " toxic=" << counts["toxic"]
                  << " missing=" << absent << std::endl;
    }
    std::ofstream out(argv[3]);
    if (!out)
        throw std::runtime_error("cannot write probe result");
    out << results.dump(2);
    return missing ? 2 : 0;
}
