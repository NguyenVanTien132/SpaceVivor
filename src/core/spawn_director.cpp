#include "core/spawn_director.hpp"
#include "spawn_director_internal.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spawn_director_model.hpp"
#include "core/spawn_placement.hpp"
#include "data/data_registry.hpp"
#include "render/camera_state.hpp"
#include "render/sprite_renderer.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"     // gBossIncoming boss warning overlay
#include "components/hazards.hpp" // ContactDamageScale: per-enemy multiplier on contact damage (0 for the Bomber)
#include "components/special_enemies.hpp"
#include "components/boss_abilities.hpp"
#include "systems/boss_ability_system.hpp" // AssignBossAbilities()
#include "systems/enemy_mutation.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "systems/devtool_state.hpp"
#include "systems/special_enemy_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/weapon_rules.hpp"
#include "progression/tech_tree.hpp"

#include <raylib.h>
#include <chrono> // non-deterministic RNG seed per run
#include <cmath>
#include <iostream>
#include <algorithm>

SpawnDirector gSpawnDirector;

#include "systems/ability_effects.hpp"
#include "core/xorshift64.hpp" // shared XorShift64 implementation

// Shared XorShift64 helpers.
// randF() and xorshift64() provided by xorshift64.hpp

// Colour and sprite come from enemies.json. EnemyColor is the single source for
// the tint, so a telegraph flash can restore the archetype's real colour instead
// of a second hardcoded copy of it (see EnemyAISystem).
Color EnemyColor(const EnemyData& d) {
    return {d.colorR, d.colorG, d.colorB, d.colorA};
}

static uint8_t spriteTypeForId(const std::string& id) {
    const EnemyData& d = gDataRegistry.getEnemy(id);
    if (!d.sprite.empty()) {
        static const std::pair<const char*, SpriteType> kNames[] = {
            {"Mimic", SpriteType::Mimic},     {"Beta", SpriteType::Beta},   {"Gamma", SpriteType::Gamma},
            {"Hollow", SpriteType::Hollow},   {"Boss", SpriteType::Boss},   {"Collector", SpriteType::Collector},
            {"Carrier", SpriteType::Carrier}, {"Toxic", SpriteType::Toxic}, {"Bomber", SpriteType::Bomber},
            {"Sonic", SpriteType::Sonic},
        };
        for (const auto& n : kNames)
            if (d.sprite == n.first)
                return static_cast<uint8_t>(n.second);

        std::cerr << "[SpawnDirector] WARNING: enemy '" << id << "' names unknown sprite '" << d.sprite
                  << "', falling back to Mimic\n";
        return static_cast<uint8_t>(SpriteType::Mimic);
    }

    std::cerr << "[SpawnDirector] WARNING: enemy '" << id << "' has no sprite field, falling back to Mimic\n";
    return static_cast<uint8_t>(SpriteType::Mimic);
}

void SpawnDirector::init(flecs::world* world, const EnvironmentDNAData& dna, const DataRegistry* dataRegistry,
                         CameraState* cameraState, BossIncomingState* bossIncomingState, uint64_t seed) {
    world_ = world;
    dna_ = dna;
    dataRegistry_ = dataRegistry;
    configGeneration_ = dataRegistry_->generation();
    cameraState_ = cameraState;
    bossIncomingState_ = bossIncomingState;
    levelIdx_ = 0;
    levelTimer_ = 0.f;
    budget_ = 0.f;

    // Seed the spawn RNG from wall-clock time so each run (and each restart, since
    // reset() calls init()) produces a different spawn sequence. Guard against a
    // zero seed, which XorShift64 cannot escape.
    const uint64_t clockSeed =
        static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    rng_ = seed ? seed : (clockSeed ? clockSeed : 0x9E3779B97F4A7C15ULL);

    const auto& hp = dataRegistry_->getHealthPickup();
    hpWaitTarget_ = (hp.waitMin + randF(rng_) * (hp.waitMax - hp.waitMin)) * gUpgradeBonuses.hpDropRateMult;
    hpWaitTimer_ = hpWaitTarget_;

    mbWaitTarget_ = 0.f;
    mbThresholdMet_ = false;
    mbWaitTimer_ = 0.f;
    mbCooldownTimer_ = 0.f;

    choiceRng_ = rng_ ^ 0xA0761D6478BD642FULL;
    placementRng_ = rng_ ^ 0xE7037ED1A0B428DBULL;
    mutationRng_ = rng_ ^ 0x8EBC6AF09C88C6E3ULL;
    if (!choiceRng_)
        choiceRng_ = 1;
    if (!placementRng_)
        placementRng_ = 2;
    if (!mutationRng_)
        mutationRng_ = 3;
    field_ = {};
    pending_ = {};
    pending_.id.clear();
    diagnostics_ = {};
    spawnRemaining_ = repoRemaining_ = pressureRemaining_ = paceTimer_ = 0.f;
    playerDps_ = dpsRefresh_ = 0.f;
    bossRecovery_ = bossAge_ = 0.f;
    wasBossAlive_ = false;
    hazardSectors_ = {};
    nextBossLevel_ = dna_.scaling.bossInterval;
    bossRemaining_ = bossDelay(nextBossLevel_, true);
}

void SpawnDirector::reset() {
    init(world_, dna_, dataRegistry_, cameraState_, bossIncomingState_);
    std::cout << "[SpawnDirector] Reset to threat level 1\n";
}

int SpawnDirector::threatLevel() const {
    return levelIdx_ + 1;
}

void SpawnDirector::pickSpawnPoint(float& outX, float& outY) {
    const SpawnPlacementResult pos = PickSpawnPlacement(
        {
            dna_,
            px_,
            py_,
            pvx_,
            pvy_,
            (cameraState_->baseWidth * 0.5f) / cameraState_->camera.zoom,
            (cameraState_->baseHeight * 0.5f) / cameraState_->camera.zoom,
        },
        placementRng_);
    outX = pos.x;
    outY = pos.y;
}

int SpawnDirector::pickWeightedEntry(const std::vector<SpawnPoolEntryData>& pool) {
    float totalW = 0.f;
    for (const auto& e : pool)
        totalW += e.weight;
    if (totalW <= 0.f)
        return 0;

    float roll = randF(choiceRng_) * totalW;
    float cum = 0.f;
    for (int i = 0; i < (int)pool.size(); ++i) {
        cum += pool[i].weight;
        if (roll < cum)
            return i;
    }
    return static_cast<int>(pool.size()) - 1;
}

flecs::entity SpawnDirector::doSpawn(const SpawnPoolEntryData& entry, float hpMult, float speedMult, float spawnX,
                                     float spawnY) {
    const auto& enemies = dataRegistry_->getAllEnemies();
    const auto found = enemies.find(entry.id);
    if (found == enemies.end())
        return {};
    const auto& d = found->second;
    // Boss must be spawned via doSpawnBoss(), not the generic pool path.
    // Boss uses its separate level-scaled size and HP path.
    if (d.id == "boss") {
        std::cerr << "[SpawnDirector] WARN: 'boss' entry reached doSpawn() - use doSpawnBoss()\n";
        return {};
    }

    AIState ai;
    ai.movementType = parseMovementType(d.movementType);
    ai.attackRange = d.attackRange;
    ai.flankOffset = d.flankOffset;
    ai.phase0Dur = d.phase0Dur;
    ai.phase1Dur = d.phase1Dur;
    ai.phase2Dur = d.phase2Dur;

    ai.fireCooldown = d.fireCooldown;
    if (d.fireCooldown > 0.f && d.fireCooldownMin > 0.f) {
        const float threatT = ComputeLinearThreatT(threatLevel(), 1, dna_.scaling.bossScaleEndLevel);
        ai.fireCooldown = d.fireCooldown + threatT * (d.fireCooldownMin - d.fireCooldown);
        ai.fireBulletSpeed = d.fireBulletSpeed * (1.0f + dna_.scaling.rangedBulletSpeedBonus * threatT);
    } else {
        ai.fireBulletSpeed = d.fireBulletSpeed;
    }
    ai.fireBulletDamage = d.fireBulletDamage;
    ai.fireBulletLifetime = d.fireBulletLifetime;
    ai.fireBulletRadius = d.fireBulletRadius;
    ai.fireTelegraphTime = d.fireTelegraphTime;
    if (ai.fireCooldown > 0.f) {
        ai.fireTimer = randF(rng_) * ai.fireCooldown;
        ai.openingShotPending = true;
    }
    if (ai.movementType == AIMovementType::StateMachine) {
        EnemyAIConfigureHollowFromEnemyData(ai, d.speed * speedMult, d.dashSpeed * speedMult, d.turnRateNormal,
                                            d.turnRate);
    } else {
        EnemyAIConfigureFromEnemyData(ai, d.speed * speedMult, d.turnRate);
    }

    Color col = EnemyColor(d);

    auto e = gPoolManager.acquire(PoolType::Enemy);
    if (!e.is_valid())
        return {};

    EnemyMutationState mutations;
    if (entry.id == "hollow")
        mutations.hasDash = true;
    if (entry.id == "gamma")
        mutations.hasRanged = true;

    // The spawn components are built locally and written with .set<> below.
    // Mutations therefore edit these locals; the director runs inside a system,
    // where reading the pooled entity back would return stale pre-reset values.
    // Archetypes take only their own share of the threat-level growth.
    const float archetypeHp = d.hp * (1.f + (hpMult - 1.f) * d.hpScale);
    HPComponent hp{archetypeHp, archetypeHp};
    HitboxComponent hitbox{d.hitboxRadius};
    bool needsHollowTag = entry.id == "hollow";
    if (d.mechanic.kind == EnemyMechanic::None)
        needsHollowTag |= applyFieldMutation(d, ai, hp, hitbox, mutations, col.r, col.g, col.b);

    e.add<EnemyTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({spawnX, spawnY})
        .set<VelocityComponent>({})
        .set<HPComponent>(hp)
        .set<HitboxComponent>(hitbox)
        .set<AIState>(ai)
        .set<EnemyMutationState>(mutations)
        .set<GemDropWeights>({d.gemWeights[0], d.gemWeights[1], d.gemWeights[2]})
        .set<ContactDamageScale>({1.f})
        .set<RenderComponent>({d.size, col.r, col.g, col.b, col.a})
        .set<SpriteComponent>({spriteTypeForId(entry.id)});

    if (needsHollowTag)
        e.add<HollowTag>();
    if (d.mechanic.kind != EnemyMechanic::None) {
        SpecialEnemyState state;
        state.tuning = d.mechanic;
        e.set<SpecialEnemyState>(state);
        if (d.mechanic.kind == EnemyMechanic::Bomber)
            e.set<ContactDamageScale>({0.f});
    }
    return e;
}

#ifdef SPACEVIVOR_DEVTOOL
flecs::entity SpawnDirector::spawnEnemyForDebug(const std::string& enemyId) {
    if (!world_ || !dataRegistry_ || enemyId.empty() || enemyId == "boss")
        return {};

    const auto& enemies = dataRegistry_->getAllEnemies();
    const auto found = enemies.find(enemyId);
    if (found == enemies.end())
        return {};
    const EnemyData& data = found->second;

    float sx = 0.f, sy = 0.f;
    pickSpawnPoint(sx, sy);
    flecs::entity enemy = doSpawn({enemyId, 1.f, data.spawnCost}, 1.f, 1.f, sx, sy);
    if (enemy.is_valid())
        enemy.add<DevToolSpawnTag>();
    return enemy;
}
#endif

void SpawnDirector::tick(float dt, float px, float py, float pvx, float pvy, int activeEnemyCount, int activeGemCount,
                         int activeHealthCount, int activeMagnetCount, GameStats* /*stats*/) {
    if (!world_)
        return;

    px_ = px;
    py_ = py;
    pvx_ = pvx;
    pvy_ = pvy;

    if (!std::isfinite(dt) || dt <= 0.f)
        return;
#ifdef SPACEVIVOR_DEVTOOL
    if (gDevToolStopDirector)
        return; // every timer waits, including the threat clock and the boss schedule
#endif
    if (configGeneration_ != dataRegistry_->generation()) {
        dna_ = dataRegistry_->getEnvironmentDNA();
        configGeneration_ = dataRegistry_->generation();
        budget_ = std::min(budget_, dna_.scaling.budgetCap);
        // Preserve the funded selection and any encounter already in progress.
        bossRemaining_ = std::min(bossRemaining_, bossDelay(nextBossLevel_, false));
    }
    levelTimer_ += dt;
    float levelDuration = ComputeLevelDuration(dna_.scaling, levelIdx_);
    while (levelTimer_ >= levelDuration) {
        levelTimer_ -= levelDuration;
        ++levelIdx_;
        levelDuration = ComputeLevelDuration(dna_.scaling, levelIdx_);
    }
    const bool bossAlive = checkBossAlive();
    if (wasBossAlive_ && !bossAlive) {
        bossRecovery_ = dna_.bossRecoverySeconds;
        diagnostics_.pace = DirectorPace::Fade;
        paceTimer_ = 0.f;
    }
    wasBossAlive_ = bossAlive;
    if (bossAlive)
        bossAge_ += dt;
    else if (bossRecovery_ > 0.f)
        bossRecovery_ = std::max(0.f, bossRecovery_ - dt);
    else {
        bossRemaining_ -= dt;
        if (bossRemaining_ <= dna_.bossWarningDuration && bossIncomingState_ && !bossIncomingState_->active)
            bossIncomingState_->trigger(std::max(0.f, bossRemaining_));
        if (bossRemaining_ <= 0.f) {
            doSpawnBoss(threatLevel());
            if (bossIncomingState_)
                bossIncomingState_->dismiss();
            wasBossAlive_ = true;
            bossAge_ = 0.f;
            nextBossLevel_ += dna_.scaling.bossInterval;
            bossRemaining_ = bossDelay(nextBossLevel_, false);
        }
    }

    updateMutationField();

    pressureRemaining_ -= dt;
    if (pressureRemaining_ <= 0.f) {
        samplePressure();
        pressureRemaining_ = dna_.pressureSampleSeconds;
    }
    paceTimer_ += dt;
    switch (diagnostics_.pace) {
    case DirectorPace::Build:
        if (diagnostics_.pressure >= dna_.pressureHigh || paceTimer_ >= dna_.buildSeconds) {
            diagnostics_.pace = DirectorPace::Peak;
            paceTimer_ = 0.f;
        }
        break;
    case DirectorPace::Peak:
        if (paceTimer_ >= dna_.peakSeconds) {
            diagnostics_.pace = DirectorPace::Fade;
            paceTimer_ = 0.f;
        }
        break;
    case DirectorPace::Fade:
        if (diagnostics_.pressure <= dna_.pressureLow) {
            diagnostics_.pace = DirectorPace::Rest;
            paceTimer_ = 0.f;
        }
        break;
    case DirectorPace::Rest:
        if (diagnostics_.pressure > dna_.pressureLow) {
            diagnostics_.pace = DirectorPace::Fade;
            paceTimer_ = 0.f;
        } else if (paceTimer_ >= dna_.restSeconds) {
            diagnostics_.pace = DirectorPace::Build;
            paceTimer_ = 0.f;
        }
        break;
    }
    const bool pressureBlocked = diagnostics_.pace == DirectorPace::Fade || diagnostics_.pace == DirectorPace::Rest ||
                                 (wasBossAlive_ && bossAge_ < dna_.bossWarningDuration) || bossRecovery_ > 0.f;
    const bool crowded = activeEnemyCount >= ComputeEnemyCap(dna_.scaling, levelIdx_);

    // Snapshot validity is checked against the atomically published registry.
    if (!pending_.id.empty()) {
        const auto& all = dataRegistry_->getAllEnemies();
        const auto found = all.find(pending_.id);
        if (found == all.end() || found->second.baseWeight <= 0.f || found->second.unlockLevel > threatLevel() ||
            pending_.cost > dna_.scaling.budgetCap) {
            pending_.id.clear();
            ++diagnostics_.canceled;
        }
    }
    // Sonic shooters are rationed (few, ramping with the level) so their waves
    // never crowd out the rest of the screen.
    auto sonicBlocked = [&](const EnemyData& enemy) {
        return enemy.mechanic.kind == EnemyMechanic::Sonic &&
               CountActiveSonicShooters(*world_) >= SonicActiveCap(enemy.mechanic, threatLevel(), enemy.unlockLevel);
    };
    if (pending_.id.empty()) {
        std::vector<SpawnPoolEntryData> pool;
        for (const auto& [id, enemy] : dataRegistry_->getAllEnemies()) {
            if (id == "boss" || id == "collector" || enemy.unlockLevel > threatLevel() || enemy.baseWeight <= 0.f)
                continue;
            if (sonicBlocked(enemy))
                continue;
            if (enemy.spawnCost <= 0 || enemy.spawnCost > dna_.scaling.budgetCap)
                continue;
            pool.push_back({id,
                            ComputeSpawnWeight(enemy.baseWeight, enemy.weightDecay, threatLevel(), enemy.unlockLevel),
                            enemy.spawnCost});
        }
        // Registry storage order cannot change the meaning of a seeded draw.
        std::sort(pool.begin(), pool.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        if (!pool.empty()) {
            pending_ = pool[pickWeightedEntry(pool)];
            diagnostics_.lastSelectedId = pending_.id;
            ++diagnostics_.selected;
            diagnostics_.pendingAge = 0.f;
        }
    }
    if (!pending_.id.empty())
        diagnostics_.pendingAge += dt;
    spawnRemaining_ = std::max(0.f, spawnRemaining_ - dt); // at most one permit, no catch-up
    if (dna_.scaling.enemyHpDpsBlend > 0.f) {
        dpsRefresh_ -= dt;
        if (dpsRefresh_ <= 0.f) {
            dpsRefresh_ = 0.5f;
            playerDps_ = ComputeCurrentPlayerDps(*world_, *dataRegistry_);
        }
        diagnostics_.playerDps = playerDps_;
    }
    if (!crowded && !pressureBlocked) {
        const float progress = levelTimer_ / levelDuration;
        budget_ = std::min(dna_.scaling.budgetCap, budget_ + ComputeBudgetRate(dna_.scaling, levelIdx_) *
                                                                 SpawnPhaseMultiplier(dna_, progress) * dt *
                                                                 (bossAlive ? dna_.bossAliveBudgetMult : 1.f));
    }
    diagnostics_.wait = DirectorWait::None;
    if (pending_.id.empty())
        diagnostics_.wait = DirectorWait::EmptyPool;
    else if (crowded)
        diagnostics_.wait = DirectorWait::Crowd;
    else if (pressureBlocked)
        diagnostics_.wait = DirectorWait::Pressure;
    else if (budget_ + 1e-5f < pending_.cost)
        diagnostics_.wait = DirectorWait::Saving;
    else if (spawnRemaining_ > 0.f)
        diagnostics_.wait = DirectorWait::Cadence;
    else if (sonicBlocked(dataRegistry_->getEnemy(pending_.id))) {
        pending_.id.clear();
        ++diagnostics_.canceled;
    } else {
        float sx = 0.f, sy = 0.f;
        const float speed = ComputeEnemySpeedMultiplier(dna_.scaling, levelIdx_);
        // Failed admission gets a bounded retry, never a new species draw.
        spawnRemaining_ = dna_.spawnInterval;
        if (!pickSafeSpawnPoint(pending_, speed, sx, sy))
            diagnostics_.wait = DirectorWait::Placement;
        else if (!doSpawn(pending_, ComputeAdaptiveEnemyHpMultiplier(dna_.scaling, levelIdx_, playerDps_), speed, sx,
                          sy)
                      .is_valid()) {
            diagnostics_.wait = DirectorWait::Pool;
            ++diagnostics_.poolFailures;
        } else {
            budget_ = std::max(0.f, budget_ - pending_.cost);
            diagnostics_.lastSpawnedId = pending_.id;
            pending_.id.clear();
            ++diagnostics_.spawned;
            diagnostics_.pendingAge = 0.f;
        }
    }
    diagnostics_.budget = budget_;
    diagnostics_.pendingId = pending_.id;
    diagnostics_.pendingCost = pending_.id.empty() ? 0.f : static_cast<float>(pending_.cost);
    repoRemaining_ -= dt;
    if (repoRemaining_ <= 0.f) {
        constexpr float kLegacyTicksPerSecond = 60.f; // repo_check_interval is still written in 60 Hz ticks
        repoRemaining_ = dna_.repoCheckInterval / kLegacyTicksPerSecond;
        repositionFarEnemies();
    }

    tickHealthPickups(dt, activeHealthCount);
    tickMagnetBoosts(dt, activeGemCount, activeMagnetCount);
}

void RegisterSpawnDirectorSystem(flecs::world& world) {
    flecs::query<const TransformComponent, const VelocityComponent> qPlayer =
        world.query_builder<const TransformComponent, const VelocityComponent>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent> qEnemies =
        world.query_builder<const TransformComponent>().with<EnemyTag>().with<ActiveTag>().build();

    flecs::query<const TransformComponent> qGems =
        world.query_builder<const TransformComponent>().with<GemTag>().with<ActiveTag>().build();

    flecs::query<const TransformComponent> qHealth =
        world.query_builder<const TransformComponent>().with<HealthPickupTag>().with<ActiveTag>().build();

    flecs::query<const TransformComponent> qMagnet =
        world.query_builder<const TransformComponent>().with<MagnetBoostTag>().with<ActiveTag>().build();

    flecs::query<GameStats> qStats = world.query_builder<GameStats>().with<PlayerTag>().with<ActiveTag>().build();

    world.system("SpawnDirectorSystem")
        .kind(PhaseCollision)
        .run([qPlayer, qEnemies, qGems, qHealth, qMagnet, qStats](flecs::iter& it) {
            float dt = it.delta_time();
            if (IsTimeFrozen(it.world()))
                return; // no spawns, threat clock waits

            float px = 0, py = 0, pvx = 0, pvy = 0;
            qPlayer.each([&](const TransformComponent& t, const VelocityComponent& v) {
                px = t.x;
                py = t.y;
                pvx = v.vx;
                pvy = v.vy;
            });

            GameStats* pStats = nullptr;
            qStats.each([&](GameStats& stats) { pStats = &stats; });

            gSpawnDirector.tick(dt, px, py, pvx, pvy, (int)qEnemies.count(), (int)qGems.count(), (int)qHealth.count(),
                                (int)qMagnet.count(), pStats);
        });
}
