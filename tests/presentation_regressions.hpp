#pragma once

// Runs the production pipeline (InitECSWorld), entity pool and hazard systems.
// A pooled entity released by a gameplay system keeps ActiveTag until the next
// sync point while its components are already reset, so the presentation phase
// must never run before that sync point.
inline int RunPresentationRegressions() {
    gDataRegistry.loadAll("data/");
    if (!gDataRegistry.isLoaded())
        throw std::runtime_error("regression data not loaded");
    int checks = 0;
    auto require = [&](bool ok, const char* message) {
        ++checks;
        if (!ok)
            throw std::runtime_error(message);
    };
    ResetUpgradeBonuses();
    gBossIncoming = {};
    gCameraState.baseWidth = 1920;
    gCameraState.baseHeight = 1080;
    gCameraState.camera.zoom = 1;
    gCameraState.camera.target = {0, 0};
    gSpatialHash.reset(gDataRegistry.getPhysics().spatialHashCellSize);

    int presented = 0, presentedAtPoolReset = 0;
    flecs::world world;
    InitECSWorld(world);
    gSpawnDirector.init(&world, gDataRegistry.getEnvironmentDNA(), &gDataRegistry, &gCameraState, &gBossIncoming, 41);
    ResetHazardsForNewRun(world, 41);

    auto drawable = world.query_builder<const TransformComponent>().with<HazardTag>().with<ActiveTag>().build();
    world.system("PresentationProbe").kind(PhaseRender).run([&presented, &presentedAtPoolReset, drawable](flecs::iter&) {
        drawable.each([&](const TransformComponent& pos) {
            ++presented;
            if (pos.x == 0.f && pos.y == 0.f)
                ++presentedAtPoolReset;
        });
    });

    const float dt = 1.f / 60.f;
    world.progress(dt); // hazard spawn hooks refuse to run before the first timed frame
    flecs::entity mine = SpawnBossMine(world, flecs::entity{}, 5000.f, 5000.f, 0.f, 0.f);
    flecs::entity rock = SpawnAsteroid(world, 6000.f, 5000.f, 0.f, 0.f);
    require(mine.is_valid() && rock.is_valid(), "hazards not spawned");
    mine.get_mut<MineHazard>().lifetimeRemaining = 3.f * dt;
    rock.get_mut<AsteroidHazard>().lifetime = 3.f * dt;
    for (int i = 0; i < 120; ++i)
        world.progress(dt);

    require(presented > 0, "hazards never reached the presentation phase");
    require(!mine.has<ActiveTag>() && !rock.has<ActiveTag>(), "hazards did not expire");
    require(presentedAtPoolReset == 0, "released hazard was presented at the pool reset position");
    std::cout << "PRESENTATION_REGRESSIONS_PASS checks=" << checks << " presented=" << presented << "\n";
    return 0;
}
