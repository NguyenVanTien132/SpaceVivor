#pragma once
#include "components/bullet_effects.hpp"
#include "components/collector.hpp"
#include <filesystem>

// Regressions for bugs that only show up in the production pipeline: the system order
// of InitECSWorld, deferred commands and the entity pool. Each block builds its own world.
inline int RunPipelineRegressions() {
    gDataRegistry.loadAll("data/");
    if (!gDataRegistry.isLoaded())
        throw std::runtime_error("regression data not loaded");
    int checks = 0;
    auto require = [&](bool ok, const char* message) {
        ++checks;
        if (!ok)
            throw std::runtime_error(message);
    };
    const float dt = 1.f / 60.f;
    // Same player as a fresh Vanguard run of this runner. The director is parked so no
    // enemy appears unless a block spawns it.
    auto makePlayer = [&](flecs::world& world, uint64_t seed = 41) {
        ResetUpgradeBonuses();
        gTechTreeBonuses = {};
        ResetCombatSystemState(seed ^ 0xE7037ED1A0B428DBULL);
        ResetBulletHitSystemState(seed ^ 0x8EBC6AF09C88C6E3ULL);
        ResetBulletFactoryState(seed ^ 0x5A17D3C0B91E44F7ULL);
        ResetBossAbilitySystemState(seed ^ 0x589965CC75374CC3ULL);
        ResetUpgradeRNG(seed);
        ResetVFXSystemState();
        gUpgradeHUDIsActive = false;
        gHitStop = {};
        gBossIncoming = {};
        gCameraState.baseWidth = 1920;
        gCameraState.baseHeight = 1080;
        gCameraState.camera.zoom = 1;
        gCameraState.camera.target = {0, 0};
        gSpatialHash.reset(gDataRegistry.getPhysics().spatialHashCellSize);
        InitECSWorld(world);
        gSpawnDirector.init(&world, gDataRegistry.getEnvironmentDNA(), &gDataRegistry, &gCameraState, &gBossIncoming,
                            seed);
        ResetHazardsForNewRun(world, seed);
        world.lookup("SpawnDirectorSystem").disable();
        const auto& pd = gDataRegistry.getPlayer();
        const auto& ship = GetPlayerShipDefinition(PlayerShipId::Vanguard);
        PlayerWeapons weapons{};
        GiveWeapon(weapons, ship.starterWeaponDefId);
        UpgradeHUDState hud{};
        hud.nextThresholdXP = calcUpgradeThresholdPower(1, pd.levelXpBase, pd.levelXpExponent);
        return world.entity("Player")
            .add<PlayerTag>()
            .add<ActiveTag>()
            .set<TransformComponent>({0, 0})
            .set<VelocityComponent>({})
            .set<HPComponent>({ship.baseHp, ship.baseHp})
            .set<HitboxComponent>({ship.hitboxRadius})
            .set<PlayerStats>({ship.baseSpeed, pd.magnetRadius, pd.acceleration, pd.drag})
            .set<DashState>(
                {ship.dashSpeed, ship.dashDuration, ship.dashCooldown, ship.iframeDuration, 0, 0, 0, 0, -1, false, false})
            .set<MagnetState>({pd.magnetRadius, true})
            .set<RenderComponent>({pd.visualSize, ship.tintR, ship.tintG, ship.tintB, 255})
            .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::Player)})
            .set<PlayerShipSelection>({ship.id})
            .set<PlayerAbilityState>({})
            .set<GameStats>({})
            .set<InputComponent>({})
            .set<PlayerWeapons>(weapons)
            .set<UpgradeHUDState>(hud)
            .set<PlayerUpgrades>({})
            .set<WeaponQueueState>({})
            .set<ResultScreenState>({})
            .set<MetaProgressionData>({});
    };

    // L03: a card batch that comes due on the step of the fatal hit must not open. The card
    // UI is hidden at 0 HP while gUpgradeHUDIsActive would keep the world frozen.
    {
        flecs::world world;
        auto player = makePlayer(world);
        world.progress(dt);
        player.get_mut<UpgradeHUDState>().pendingBatches = 1;
        player.get_mut<HPComponent>().current = 0.f;
        world.progress(dt);
        require(player.get<ResultScreenState>().triggered, "L03: the fatal hit was not processed");
        require(!player.get<UpgradeHUDState>().active && !gUpgradeHUDIsActive, "L03: card HUD opened for a dead player");
        require(player.get<UpgradeHUDState>().pendingBatches == 1, "L03: pending batch was consumed at 0 HP");
    }
    {
        flecs::world world;
        auto player = makePlayer(world);
        world.progress(dt);
        player.get_mut<HPComponent>().current = 0.f;
        player.get_mut<UpgradeHUDState>().active = true;
        gUpgradeHUDIsActive = true;
        world.progress(dt);
        require(!player.get<UpgradeHUDState>().active && !gUpgradeHUDIsActive,
                "L03: card HUD stayed open over a dead player");
    }
    {
        // Revive restores HP in CombatSystem, before the HUD system runs. The batch stays
        // pending through the revive i-frames and opens afterwards.
        flecs::world world;
        auto player = makePlayer(world);
        PlayerUpgrades upgrades{};
        upgrades.stacks[int(UpgradeID::Revive)] = 1;
        player.set<PlayerUpgrades>(upgrades);
        RecomputeUpgradeBonuses(upgrades);
        world.progress(dt);
        player.get_mut<UpgradeHUDState>().pendingBatches = 1;
        player.get_mut<HPComponent>().current = 0.f;
        world.progress(dt);
        require(player.get<HPComponent>().current > 0.f, "L03: revive did not restore HP");
        require(player.get<UpgradeHUDState>().pendingBatches == 1, "L03: revive consumed the pending batch");
        for (int i = 0; i < 600 && !player.get<UpgradeHUDState>().active; ++i)
            world.progress(dt);
        require(player.get<UpgradeHUDState>().active && gUpgradeHUDIsActive, "L03: revived player lost the card HUD");
    }

    // L04: a dash pressed during a hit-stop (time scale 0, as TickGameplayWorld sets it)
    // stays buffered and starts on the first step that advances time.
    {
        flecs::world world;
        auto player = makePlayer(world);
        world.progress(dt);
        player.get_mut<InputComponent>().dashBufferTimer = gDataRegistry.getPlayer().dashBufferWindow;
        world.set_time_scale(0.f);
        for (int i = 0; i < 3; ++i)
            world.progress(dt);
        require(!player.get<DashState>().isActive && !player.get<DashState>().iframeActive,
                "L04: dash started inside a frozen step");
        require(player.get<GameStats>().dashCount == 0, "L04: dash counted inside a frozen step");
        require(player.get<InputComponent>().dashBufferTimer > 0.f, "L04: buffered dash lost during the freeze");
        world.set_time_scale(1.f);
        world.progress(dt);
        require(player.get<DashState>().isActive && player.get<DashState>().iframeActive,
                "L04: buffered dash did not start after the freeze");
        require(player.get<GameStats>().dashCount == 1, "L04: dash not counted once after the freeze");
    }

    // L05: a kit or magnet that expires this step is released first; its ActiveTag removal
    // is deferred and its position is already back at the origin. It must not be collected.
    {
        flecs::world world;
        auto player = makePlayer(world);
        world.progress(dt);
        player.get_mut<HPComponent>().current = 100.f;
        const auto& cfg = gDataRegistry.getHealthPickup();
        auto spawnKit = [&](float x, float y) {
            auto kit = gPoolManager.acquire(PoolType::HealthPickup);
            kit.add<ActiveTag>()
                .set<TransformComponent>({x, y})
                .set<HitboxComponent>({cfg.hitboxRadius})
                .set<HealthPickupData>({cfg.healAmount})
                .set<RenderComponent>({cfg.size, 0, 220, 180, 255})
                .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::HealthPickup)});
            return kit;
        };
        auto farKit = spawnKit(2000.f, 0.f).set<PickupLifetime>({dt * .5f});
        auto nearKit = spawnKit(0.f, 0.f).set<PickupLifetime>({dt * .5f});
        auto magnet = gPoolManager.acquire(PoolType::MagnetBoost);
        magnet.add<ActiveTag>().set<TransformComponent>({2000.f, 0.f}).set<HitboxComponent>({8.f}).set<PickupLifetime>(
            {dt * .5f});
        auto gem = gPoolManager.acquire(PoolType::Gem);
        gem.add<ActiveTag>().set<TransformComponent>({3000.f, 0.f}).set<GemData>({});
        world.progress(dt);
        require(!farKit.has<ActiveTag>() && !nearKit.has<ActiveTag>() && !magnet.has<ActiveTag>(),
                "L05: pickups did not expire");
        require(player.get<HPComponent>().current == 100.f, "L05: an expired kit healed the player");
        require(!gem.has<MagnetizedTag>(), "L05: an expired magnet pulled the gems");

        // A kit with no lifetime, and one with time left, are still collected.
        spawnKit(0.f, 0.f);
        world.progress(dt);
        require(player.get<HPComponent>().current == 100.f + cfg.healAmount, "L05: a permanent kit was not collected");
        spawnKit(0.f, 0.f).set<PickupLifetime>({10.f});
        world.progress(dt);
        require(player.get<HPComponent>().current == 100.f + 2.f * cfg.healAmount, "L05: a live kit was not collected");
    }

    // L06: a gem released this step (expired, or collected by the player) is back at the
    // origin with ActiveTag still set. A Collector standing there must not pocket the freed slot.
    {
        flecs::world world;
        auto player = makePlayer(world);
        // Far away: a Collector inside the player's view only flees.
        player.set<TransformComponent>({5000.f, 0.f});
        world.progress(dt);
        const auto& data = gDataRegistry.getEnemy("collector");
        AIState ai{};
        ai.speed = data.speed;
        auto collector = gPoolManager.acquire(PoolType::Enemy);
        collector.add<ActiveTag>()
            .set<CollectorState>({})
            .set<TransformComponent>({8.f, 0.f})
            .set<VelocityComponent>({})
            .set<HPComponent>({data.hp, data.hp})
            .set<HitboxComponent>({data.hitboxRadius})
            .set<AIState>(ai)
            .set<ContactDamageScale>({0.f});
        auto spawnGem = [&](float x, float y, float lifetime) {
            auto gem = gPoolManager.acquire(PoolType::Gem);
            gem.add<ActiveTag>().set<TransformComponent>({x, y}).set<HitboxComponent>({5.f}).set<GemData>(
                {1, 1.f, lifetime});
            return gem;
        };
        auto expiring = spawnGem(3000.f, 0.f, dt * .5f);
        auto collected = spawnGem(5000.f, 0.f, 30.f);
        world.progress(dt);
        require(!expiring.has<ActiveTag>() && !collected.has<ActiveTag>(), "L06: gems were not released");
        require(player.get<GameStats>().gemsCollected == 1, "L06: the player did not collect its gem");
        require(collector.get<CollectorState>().gems.empty(), "L06: Collector kept the id of a released gem");
        require(gPoolManager.available(PoolType::Gem) == gPoolManager.total(PoolType::Gem),
                "L06: released gems are missing from the pool");

        // A live gem next to the Collector is still taken.
        auto live = spawnGem(10.f, 0.f, 30.f);
        world.progress(dt);
        require(collector.get<CollectorState>().gems.size() == 1 && collector.get<CollectorState>().gems[0] == live.id(),
                "L06: Collector no longer takes a live gem");
    }

    // L07: two bosses dying in one step drop one weapon batch and queue the other. The first
    // batch is still a set of deferred commands when WeaponEntitySystem runs, and an empty
    // map there must not release the queued batch on top of it.
    {
        flecs::world world;
        auto player = makePlayer(world);
        world.progress(dt);
        for (const float x : {-6000.f, 6000.f}) {
            world.entity()
                .add<ActiveTag>()
                .add<EnemyTag>()
                .add<BossTag>()
                .set<MotionSegmentComponent>({})
                .set<TransformComponent>({x, 6000.f})
                .set<VelocityComponent>({})
                .set<HPComponent>({0.f, 100.f})
                .set<HitboxComponent>({40.f})
                .set<AIState>({})
                .set<BossDamageCapState>({})
                .set<RenderComponent>({40.f, 255, 255, 255, 255})
                .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::Boss)});
        }
        auto weapons =
            world.query_builder<WeaponPickupData>().with<WeaponEntityTag>().with<ActiveTag>().build();
        auto bosses = world.query_builder<>().with<BossTag>().build();
        const int dropCount = gDataRegistry.getPlayer().weaponDropCount;
        for (int i = 0; i < 4 && bosses.count() > 0; ++i)
            world.progress(dt);
        require(bosses.count() == 0, "L07: bosses were not torn down");
        world.progress(dt);
        const WeaponQueueState queue = player.get<WeaponQueueState>();
        require(weapons.count() == dropCount, "L07: two weapon batches are on the map at once");
        require(queue.pendingBatches == 1 && queue.activeGroupId != -1, "L07: second batch was not kept in the queue");

        // Once the first batch times out, the queued one takes its place.
        weapons.each([&](WeaponPickupData& pickup) { pickup.lifetime = dt * .5f; });
        for (int i = 0; i < 3; ++i)
            world.progress(dt);
        const WeaponQueueState after = player.get<WeaponQueueState>();
        require(weapons.count() == dropCount, "L07: queued batch did not replace the expired one");
        require(after.pendingBatches == 0 && after.activeGroupId != queue.activeGroupId,
                "L07: queue did not advance to the second batch");
    }

    // L09: the pickup systems read the collection radius on every run, so a hot reload of
    // balance_config.json takes effect without re-registering them.
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "spacevivor_pipeline_l09";
        fs::remove_all(dir);
        fs::create_directories(dir);
        for (const auto& entry : fs::directory_iterator("data"))
            if (entry.is_regular_file())
                fs::copy_file(entry.path(), dir / entry.path().filename());
        Json balance;
        std::ifstream(dir / "balance_config.json") >> balance;
        const float oldRadius = gDataRegistry.getPlayer().pickupCollectionRadius;
        balance["player"]["pickup_collection_radius"] = oldRadius + 100.f;
        std::ofstream(dir / "balance_config.json") << balance.dump(2);

        flecs::world world;
        auto player = makePlayer(world);
        world.progress(dt);
        player.get_mut<HPComponent>().current = 100.f;
        const auto& cfg = gDataRegistry.getHealthPickup();
        // Outside the old radius, inside the new one.
        auto kit = gPoolManager.acquire(PoolType::HealthPickup);
        kit.add<ActiveTag>()
            .set<TransformComponent>({oldRadius + cfg.hitboxRadius + 30.f, 0.f})
            .set<HitboxComponent>({cfg.hitboxRadius})
            .set<HealthPickupData>({cfg.healAmount});
        const float weaponRadius = gDataRegistry.getVFX().weaponPickupRadius;
        auto weapon = world.entity()
                          .add<ActiveTag>()
                          .add<WeaponEntityTag>()
                          .set<TransformComponent>({0.f, oldRadius + weaponRadius + 30.f})
                          .set<HitboxComponent>({weaponRadius})
                          .set<RenderComponent>({weaponRadius, 255, 255, 255, 230})
                          .set<WeaponPickupData>({1, 30.f, 99});
        const int weaponsBefore = player.get<PlayerWeapons>().count;
        world.progress(dt);
        require(kit.has<ActiveTag>() && player.get<HPComponent>().current == 100.f,
                "L09: kit outside the configured radius was collected");
        require(weapon.is_alive() && player.get<PlayerWeapons>().count == weaponsBefore,
                "L09: weapon outside the configured radius was collected");
        gDataRegistry.loadAll(dir.string());
        const bool reloaded = gDataRegistry.getPlayer().pickupCollectionRadius == oldRadius + 100.f;
        world.progress(dt);
        const bool collected = !kit.has<ActiveTag>() && player.get<HPComponent>().current == 100.f + cfg.healAmount;
        const bool weaponTaken = !weapon.is_alive() && player.get<PlayerWeapons>().count == weaponsBefore + 1;
        gDataRegistry.loadAll("data/");
        fs::remove_all(dir);
        require(reloaded, "L09: the reload with a larger radius was not accepted");
        require(collected, "L09: pickup radius still the one captured at registration");
        require(weaponTaken, "L09: weapon pickup radius still the one captured at registration");
        require(gDataRegistry.getPlayer().pickupCollectionRadius == oldRadius, "L09: shipped data not restored");
    }

    // L15: bullets are spawned inside a system, where the effects just attached are still
    // deferred commands and a recycled slot still carries the effects of its last bullet.
    // The pierce proc and the tech-tree crit bonus must follow the weapon definition.
    {
        flecs::world world;
        makePlayer(world);
        gUpgradeBonuses.cardPierceChance = 1.f; // every bullet that may pierce rolls the proc
        gTechTreeBonuses.critChanceAdd = .1f;
        std::vector<int> toSpawn;
        world.system("L15Probe").kind(PhaseCombat).run([&toSpawn](flecs::iter&) {
            for (int id : toSpawn)
                SpawnPlayerBullet(9000.f, 9000.f, 0.f, 0.f, gDataRegistry.getWeapon(id));
            toSpawn.clear();
        });
        auto bullets = world.query_builder<const BulletComponent>().with<BulletTag>().with<ActiveTag>().build();
        auto bulletOf = [&](int weaponId) {
            flecs::entity found;
            bullets.each([&](flecs::entity e, const BulletComponent& b) {
                if (b.weaponId == weaponId)
                    found = e;
            });
            if (!found.is_valid())
                throw std::runtime_error("L15: probe bullet missing");
            return found;
        };
        auto pierce = [](flecs::entity e) { return e.has<PierceData>() ? e.get<PierceData>().remaining : 0; };
        world.progress(dt);
        toSpawn = {3, 5, 2, 22, 0, 1}; // bomb, ricochet, piercing, piercing ultimate, short, scatter
        world.progress(dt);
        const auto bomb = bulletOf(3), shortGun = bulletOf(0);
        require(bomb.has<AOEData>() && pierce(bomb) == 0, "L15: a bomb received Pierce");
        require(bulletOf(5).has<RicochetData>() && pierce(bulletOf(5)) == 0, "L15: a ricochet bullet received Pierce");
        require(pierce(bulletOf(2)) == 4, "L15: piercing gun (3) with the proc is not 4");
        require(pierce(bulletOf(22)) == PierceData::kMaxTracked, "L15: piercing ultimate lost its pierce count");
        require(pierce(shortGun) == 2, "L15: short gun with the proc is not 2");
        const auto& defaults = gDataRegistry.getBulletEffectDefaults();
        const CriticalHitData shortCrit = shortGun.get<CriticalHitData>();
        const CriticalHitData scatterCrit = bulletOf(1).get<CriticalHitData>();
        require(std::abs(shortCrit.chance - .2f) < 1e-5f && std::abs(shortCrit.multiplier - 1.5f) < 1e-5f,
                "L15: short gun crit is not its own 0.1 plus the tech-tree 0.1");
        require(std::abs(scatterCrit.chance - .1f) < 1e-5f &&
                    std::abs(scatterCrit.multiplier - defaults.critMultiplier) < 1e-5f,
                "L15: scatter gun crit is not the tech-tree bonus alone");

        // Recycled slots: a short-gun bullet on the bomb's slot, a scatter bullet on the short gun's.
        gPoolManager.release(shortGun, PoolType::Bullet);
        gPoolManager.release(bomb, PoolType::Bullet);
        toSpawn = {0, 1};
        world.progress(dt);
        require(bulletOf(0) == bomb && bulletOf(1) == shortGun, "L15: probe did not reuse the released slots");
        require(!bomb.has<AOEData>() && pierce(bomb) == 2, "L15: bullet on a bomb's old slot was refused Pierce");
        const CriticalHitData reusedCrit = shortGun.get<CriticalHitData>();
        require(std::abs(reusedCrit.chance - .1f) < 1e-5f, "L15: scatter bullet inherited the old slot's crit chance");
        ResetUpgradeBonuses();
        gTechTreeBonuses = {};
    }

    // L11: an enemy spawned by the director is a deferred command during its spawn step.
    // The hash holds it from the following step on, which is what the comments now state.
    {
        flecs::world world;
        makePlayer(world);
        world.lookup("SpawnDirectorSystem").enable();
        world.lookup("WeaponFireSystem").disable();
        auto enemies = world.query_builder<const TransformComponent>().with<EnemyTag>().with<ActiveTag>().build();
        for (int i = 0; i < 600 && enemies.count() == 0; ++i)
            world.progress(dt);
        const int spawned = enemies.count();
        require(spawned > 0, "L11: the director spawned nothing in 10 s");
        world.progress(dt);
        int indexed = 0;
        std::vector<flecs::entity_t> ids;
        enemies.each([&](flecs::entity e, const TransformComponent& pos) {
            ids.clear();
            gSpatialHash.query(pos.x, pos.y, 1.f, ids);
            indexed += std::find(ids.begin(), ids.end(), e.id()) != ids.end();
        });
        require(indexed >= spawned, "L11: a spawned enemy is still missing from the hash one step later");
    }

    // L16: an enemy slot released by CombatSystem keeps ActiveTag until the merge while it is
    // already reset to the origin. WeaponFireSystem, later in the step, must not aim at it.
    {
        flecs::world world;
        auto player = makePlayer(world);
        player.set<TransformComponent>({40.f, 0.f});
        player.get_mut<PlayerWeapons>().slots[0].cooldownTimer = 10.f; // hold fire until the release step
        world.progress(dt);
        auto spawnEnemy = [&](float x, float y, float hp) {
            auto e = gPoolManager.acquire(PoolType::Enemy);
            e.add<ActiveTag>()
                .set<TransformComponent>({x, y})
                .set<VelocityComponent>({})
                .set<HPComponent>({hp, 100.f})
                .set<HitboxComponent>({10.f})
                .set<GemDropWeights>({100.f, 0.f, 0.f});
            return e;
        };
        spawnEnemy(400.f, 0.f, 100.f);
        auto dying = spawnEnemy(-300.f, 300.f, 0.f);
        world.progress(dt); // the dead enemy receives DeadTag
        require(dying.has<DeadTag>(), "L16: enemy at 0 HP was not marked dead");
        player.get_mut<PlayerWeapons>().slots[0].cooldownTimer = 0.f;
        world.progress(dt); // CombatSystem releases the slot, then the weapon fires
        require(!dying.has<ActiveTag>(), "L16: dead enemy was not released");
        int fired = 0, towardOrigin = 0;
        world.query_builder<const VelocityComponent>().with<BulletTag>().with<ActiveTag>().build().each(
            [&](const VelocityComponent& v) {
                ++fired;
                towardOrigin += v.vx < 0.f;
            });
        require(fired > 0, "L16: the weapon did not fire on the release step");
        require(towardOrigin == 0, "L16: bullets were aimed at a released enemy slot at the origin");
    }

    // L14: a piercing bullet remembers the ids it has hit. A pooled enemy keeps its id across
    // lifetimes, so the next enemy on a released slot must not count as "already hit".
    {
        flecs::world world;
        auto player = makePlayer(world);
        player.get_mut<PlayerWeapons>().slots[0].cooldownTimer = 10.f; // only the probe bullet flies
        world.progress(dt);
        auto spawnEnemy = [&](float hp) {
            auto e = gPoolManager.acquire(PoolType::Enemy);
            e.add<ActiveTag>()
                .set<TransformComponent>({3000.f, 0.f})
                .set<VelocityComponent>({})
                .set<HPComponent>({hp, 100.f})
                .set<HitboxComponent>({10.f})
                .set<GemDropWeights>({100.f, 0.f, 0.f});
            return e;
        };
        auto first = spawnEnemy(1.f);
        SpawnPlayerBullet(3000.f, 0.f, 1.f, 0.f, gDataRegistry.getWeapon(22)); // piercing ultimate
        for (int i = 0; i < 8 && first.has<ActiveTag>(); ++i)
            world.progress(dt);
        require(!first.has<ActiveTag>(), "L14: the first target was not killed and released");
        auto second = spawnEnemy(100.f);
        require(second == first, "L14: the pool did not hand out the released slot again");
        for (int i = 0; i < 3; ++i)
            world.progress(dt);
        require(second.get<HPComponent>().current < 100.f, "L14: piercing bullet ignored the new enemy on a reused slot");
        const float afterFirstHit = second.get<HPComponent>().current;
        for (int i = 0; i < 3; ++i)
            world.progress(dt);
        require(second.get<HPComponent>().current == afterFirstHit, "L14: piercing bullet hit the same enemy twice");
    }

    // Q10: choosing or skipping a card closes the HUD and holds the world still for
    // player.hud_resume_delay through the hit-stop timer. Closing it over a dead player does not.
    {
        const float resumeDelay = gDataRegistry.getPlayer().hudResumeDelay;
        require(resumeDelay > 0.f, "Q10: data/balance_config.json sets no player.hud_resume_delay");
        auto openCards = [&](flecs::world& world, flecs::entity player) {
            world.progress(dt);
            player.get_mut<UpgradeHUDState>().pendingBatches = 1;
            for (int i = 0; i < 600 && !player.get<UpgradeHUDState>().active; ++i)
                world.progress(dt);
            require(player.get<UpgradeHUDState>().active && gUpgradeHUDIsActive, "Q10: the card HUD did not open");
            gHitStop = {};
        };
        {
            flecs::world world;
            auto player = makePlayer(world);
            openCards(world, player);
            player.get_mut<UpgradeHUDState>().clickedCardIdx = 0;
            world.progress(dt);
            require(!player.get<UpgradeHUDState>().active && !gUpgradeHUDIsActive,
                    "Q10: a chosen card left the HUD open");
            require(player.get<GameStats>().upgradeCount == 1, "Q10: the chosen card was not applied once");
            require(gHitStop.timer == resumeDelay, "Q10: no resume delay after a card was chosen");
        }
        {
            flecs::world world;
            auto player = makePlayer(world);
            openCards(world, player);
            player.get_mut<InputComponent>().skipBatch = true;
            world.progress(dt);
            require(!player.get<UpgradeHUDState>().active && !gUpgradeHUDIsActive,
                    "Q10: a skipped batch left the HUD open");
            require(player.get<GameStats>().upgradeCount == 0, "Q10: a skipped batch applied a card");
            require(gHitStop.timer == resumeDelay, "Q10: no resume delay after a batch was skipped");
        }
        {
            // The fatal hit raises its own hit-stop in CombatSystem; the HUD must add nothing to it.
            flecs::world world;
            auto player = makePlayer(world);
            openCards(world, player);
            player.get_mut<HPComponent>().current = 0.f;
            world.progress(dt);
            require(!player.get<UpgradeHUDState>().active && !gUpgradeHUDIsActive, "Q10: the HUD stayed open at 0 HP");
            require(gHitStop.timer == gDataRegistry.getVFX().hitStopDuration,
                    "Q10: closing the HUD over a dead player added a resume delay");
        }
    }

    std::cout << "PIPELINE_REGRESSIONS_PASS checks=" << checks << "\n";
    return 0;
}
