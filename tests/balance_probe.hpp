#pragma once

// Controlled stat benches. Real ECS/fire/hit/AI code; no render/audio device.
// Geometry, target motion and upgrade presets are explicit in each JSON spec.
#include "systems/bullet_factory.hpp"
#include "systems/devtool_state.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "core/spawn_director_model.hpp"
#include "components/boss_abilities.hpp"

inline Json RunStatProbe(const Json& spec) {
    const uint64_t seed = spec.value("seed", 1);
    const int weapon = spec.value("weapon", 0), threat = spec.value("threat", 1);
    const int copies = spec.value("copies", 1);
    const std::string scenario = spec.value("scenario", std::string("single"));
    const std::string enemyKey = spec.value("enemy", std::string("mimic"));
    const float duration = spec.value("duration", 15.f), dt = spec.value("dt", 1.f / 60.f);
    const float distance = spec.value("distance", 200.f);
    const auto& pd = gDataRegistry.getPlayer();
    const auto& dna = gDataRegistry.getEnvironmentDNA();
    const auto& ed = gDataRegistry.getEnemy(enemyKey);
    const bool boss = enemyKey == "boss";
    ResetUpgradeBonuses();
    gTechTreeBonuses = {};
    audioCounts.clear();
    ResetCombatSystemState(seed ^ 0xE7037ED1A0B428DBULL);
    ResetBulletHitSystemState(seed ^ 0x8EBC6AF09C88C6E3ULL);
    ResetBulletFactoryState(seed ^ 0x5A17D3C0B91E44F7ULL);
    ResetBossAbilitySystemState(seed ^ 0x589965CC75374CC3ULL);
    ResetUpgradeRNG(seed);
    ResetVFXSystemState();
    gUpgradeHUDIsActive = false;
    gDevToolPlayerInvincible = true;
    PlayerUpgrades ug{};
    if (spec.value("power", std::string("fresh")) == "stage") {
        const int stacks = threat >= 20 ? 6 : threat >= 6 ? 3 : 0;
        ug.stacks[int(UpgradeID::AllDMG)] = static_cast<uint8_t>(stacks);
        ug.stacks[int(UpgradeID::AllCDR)] = static_cast<uint8_t>(stacks);
        RecomputeUpgradeBonuses(ug);
    }
    // "cards": {"<UpgradeID>": stacks} holds those cards for the whole probe, so
    // card values can be compared with no run-to-run noise.
    if (spec.contains("cards") && spec["cards"].is_object()) {
        for (auto it = spec["cards"].begin(); it != spec["cards"].end(); ++it) {
            const int id = std::stoi(it.key());
            if (id >= 0 && id < kUpgradeCount)
                ug.stacks[id] = static_cast<uint8_t>(it.value().get<int>());
        }
        RecomputeUpgradeBonuses(ug);
    }
    gSpatialHash.reset(gDataRegistry.getPhysics().spatialHashCellSize);
    gCameraState.baseWidth = 1920;
    gCameraState.baseHeight = 1080;
    gCameraState.camera.zoom = 1;
    gCameraState.camera.target = {0, 0};
    gCameraState.followSpeed = 3;
    flecs::world world;
    InitECSWorld(world);
    // Suppress ambient content only. Unnamed SpatialHash, actual fire/hit,
    // movement, corpse processing, on-kill chains and VFX remain production.
    for (const char* name : {"SpawnDirectorSystem", "EnemyCrowdSeparation", "HazardMotionRestoreSystem",
                             "HazardMovementSystem", "HazardCombatSystem", "BossAbilitySystem", "PlayerAbilitySystem",
                             "CollectorMovement", "CollectorCombat", "ContextualHUDSystem", "UpgradeThresholdSystem"}) {
        auto s = world.lookup(name);
        if (!s.is_valid())
            throw std::runtime_error(std::string("missing bench system: ") + name);
        s.disable();
    }
    if (scenario != "decoy" && scenario != "pursuit")
        world.lookup("EnemyAISystem").disable();
    if (scenario == "sweep" || scenario == "corridor")
        world.lookup("WeaponFireSystem").disable();
    PlayerWeapons pw{};
    if (weapon >= 0)
        for (int i = 0; i < copies; ++i)
            pw.slots[pw.count++] = {weapon, 0.f, weapon >= 20 ? 3 : 1, weapon >= 20};
    auto player = world.entity("ProbePlayer")
                      .add<PlayerTag>()
                      .add<ActiveTag>()
                      .set<TransformComponent>({0, 0})
                      .set<VelocityComponent>({scenario == "decoy" ? 1.f : 0.f, 0})
                      .set<HPComponent>({pd.hp, pd.hp})
                      .set<HitboxComponent>({pd.hitboxRadius})
                      .set<PlayerStats>({pd.speed, pd.magnetRadius, pd.acceleration, pd.drag})
                      .set<DashState>({})
                      .set<MagnetState>({pd.magnetRadius, true})
                      .set<RenderComponent>({pd.visualSize, 255, 255, 255, 255})
                      .set<GameStats>({})
                      .set<PlayerWeapons>(pw)
                      .set<PlayerUpgrades>(ug)
                      .set<WeaponQueueState>({})
                      .set<MetaProgressionData>({});
    // "ship": id selects a ship so its passive is active; no InputComponent, so the
    // E ability never fires and the bench still has controlled velocity.
    if (spec.contains("ship"))
        player.set<PlayerShipSelection>({static_cast<PlayerShipId>(spec["ship"].get<int>())});
    const float hpMult = ComputeEnemyHpMultiplier(dna.scaling, threat - 1);
    const float speedMult = ComputeEnemySpeedMultiplier(dna.scaling, threat - 1);
    const float bossT = ComputeBossScaleT(dna.scaling, threat);
    const float radius =
        spec.value("radius", boss ? ed.easySize + (ed.hardSize - ed.easySize) * bossT : ed.hitboxRadius);
    const float targetHp = spec.value(
        "hp", boss ? ComputeBossHPWithPlayerDps(dna.scaling, threat,
                                                350.f * gUpgradeBonuses.allDamageMult / gUpgradeBonuses.allCDRMult)
              : enemyKey == "collector" ? ed.hp
                                        : ed.hp * hpMult);
    const int count = spec.value("count", scenario == "cluster" ? 24
                                          : scenario == "line"  ? 12
                                          : scenario == "decoy" ? 8
                                                                : 1);
    struct Target {
        flecs::entity e;
        float previousHp;
        float ttk = -1;
    };
    std::vector<Target> targets;
    auto makeEnemy = [&](float x, float y, float hp, bool isBoss) {
        auto e = isBoss ? world.entity() : gPoolManager.acquire(PoolType::Enemy);
        if (!e.is_valid())
            throw std::runtime_error("probe enemy allocation");
        AIState ai{};
        ai.movementType = AIMovementType::DirectSeek;
        EnemyAIConfigureFromEnemyData(ai, ed.speed * speedMult, ed.turnRate);
        e.add<EnemyTag>()
            .add<ActiveTag>()
            .set<TransformComponent>({x, y})
            .set<VelocityComponent>({})
            .set<HitboxComponent>({radius})
            .set<HPComponent>({hp, hp})
            .set<AIState>(ai)
            .set<RenderComponent>({boss ? radius : ed.size, 255, 255, 255, 255})
            .set<SpriteComponent>({static_cast<uint8_t>(boss ? SpriteType::Boss : SpriteType::Mimic)})
            .set<GemDropWeights>({100, 0, 0});
        if (isBoss) {
            e.add<BossTag>();
            e.set<BossDamageCapState>({});
        }
        return e;
    };
    for (int i = 0; i < count; ++i) {
        float x = distance, y = 0;
        if (scenario == "cluster" || scenario == "support") {
            x += float(i % 6) * 36.f;
            y = (float(i / 6) - 1.5f) * 36.f;
        }
        if (scenario == "line")
            x += float(i) * 55.f;
        if (scenario == "corridor") {
            x = i == 0 ? distance : -distance;
            y = 0;
        }
        if (scenario == "decoy") {
            x = -distance - float(i / 4) * 40.f;
            y = (i % 4 - 1.5f) * 35.f;
        }
        auto e = makeEnemy(x, y, targetHp, boss);
        targets.push_back({e, targetHp, -1});
    }
    if (scenario == "sweep" || scenario == "corridor") {
        const auto& def = gDataRegistry.getWeapon(weapon);
        const float speed = spec.value("projectile_speed", def.bulletSpeed);
        SpawnPlayerBullet(0, 0, speed, 0, def);
    }
    int frame = 0, externalKills = 0, peakBullets = 0, peakFx = 0;
    double removed = 0, exposure = 0;
    float firstHit = -1, maxBulletSpeed = 0, maxTravel = 0;
    auto qBullets = world.query_builder<const TransformComponent, const VelocityComponent>()
                        .with<BulletTag>()
                        .with<ActiveTag>()
                        .build();
    auto qFx = world.query_builder<>().with<ExplosionFxTag>().with<ActiveTag>().build();
    const int steps = static_cast<int>(std::ceil(duration / dt));
    for (; frame < steps; ++frame) {
        if (scenario == "support" && frame % std::max(1, int(1.f / dt)) == 0) {
            makeEnemy(distance, 0, 0, false);
            ++externalKills; // actual production on-kill path
        }
        for (auto& tr : targets)
            if (tr.ttk < 0 && tr.e.is_alive() && tr.e.has<ActiveTag>()) {
                auto p = tr.e.get<TransformComponent>();
                if (scenario == "orbit") {
                    const float speed = ed.speed * speedMult;
                    const float len = std::max(1.f, std::hypot(p.x, p.y));
                    tr.e.set<VelocityComponent>({-p.y / len * speed, p.x / len * speed});
                } else if (scenario == "retreat")
                    tr.e.set<VelocityComponent>({ed.speed, 0});
                if (std::hypot(p.x - player.get<TransformComponent>().x, p.y - player.get<TransformComponent>().y) <
                    radius + pd.hitboxRadius)
                    exposure += dt;
            }
        world.progress(dt);
        const float t = (frame + 1) * dt;
        for (auto& tr : targets)
            if (tr.ttk < 0) {
                const float hp =
                    tr.e.is_alive() && tr.e.has<ActiveTag>() ? std::max(0.f, tr.e.get<HPComponent>().current) : 0.f;
                const float dmg = std::max(0.f, tr.previousHp - hp);
                removed += dmg;
                if (dmg > 0 && firstHit < 0)
                    firstHit = t;
                tr.previousHp = hp;
                if (hp <= 0)
                    tr.ttk = t;
            }
        qBullets.each([&](const TransformComponent& p, const VelocityComponent& v) {
            maxBulletSpeed = std::max(maxBulletSpeed, std::hypot(v.vx, v.vy));
            maxTravel = std::max(maxTravel, std::hypot(p.x, p.y));
        });
        peakBullets = std::max(peakBullets, int(qBullets.count()));
        peakFx = std::max(peakFx, int(qFx.count()));
    }
    Json deaths = Json::array();
    int kills = 0;
    for (const auto& tr : targets) {
        deaths.push_back(tr.ttk < 0 ? Json(nullptr) : Json(tr.ttk));
        if (tr.ttk >= 0)
            ++kills;
    }
    const auto gs = player.get<GameStats>();
    Json result = {{"spec", spec},
                   {"target_hp", targetHp},
                   {"target_radius", radius},
                   {"target_count", count},
                   {"duration", steps * dt},
                   {"first_hit_s", firstHit < 0 ? Json(nullptr) : Json(firstHit)},
                   {"target_ttk_s", deaths},
                   {"targets_killed", kills},
                   {"hp_removed", removed},
                   {"hp_removed_per_s", removed / (steps * dt)},
                   {"recorded_damage_including_overkill", gs.totalDamage},
                   {"direct_hit_events", audioCounts[SoundID::kBulletImpact]},
                   {"external_kill_triggers", externalKills},
                   {"player_contact_exposure_s", exposure},
                   {"peak_bullets", peakBullets},
                   {"peak_explosions", peakFx},
                   {"max_projectile_speed", maxBulletSpeed},
                   {"max_projectile_distance_from_origin", maxTravel},
                   {"pool_failures", gPoolManager.acquireFailures()},
                   {"suppressed_texts", SuppressedDamageTextCount()}};
    gDevToolPlayerInvincible = false;
    return result;
}

inline int RunStatProbeBatch(int argc, char** argv) {
    if (argc < 4)
        throw std::runtime_error("--probe spec.json results.json [data-dir=data/]");
    std::ifstream in(argv[2]);
    Json specs;
    in >> specs;
    gDataRegistry.loadAll(argc > 4 ? argv[4] : "data/");
    if (!gDataRegistry.isLoaded())
        throw std::runtime_error("probe data load");
    Json rows = Json::array();
    int n = 0;
    for (const auto& spec : specs) {
        rows.push_back(RunStatProbe(spec));
        if (++n % 100 == 0)
            std::cout << "PROBES " << n << std::endl;
    }
    std::ofstream out(argv[3]);
    if (!out)
        throw std::runtime_error("probe output");
    out << rows.dump(2);
    std::cout << "PROBES complete " << n << std::endl;
    return 0;
}
