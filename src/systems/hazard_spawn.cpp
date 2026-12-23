#include "hazard_internal.hpp"

#include "components/boss_abilities.hpp"
#include "components/bullet_effects.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/physics.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spawn_director.hpp"
#include "render/camera_state.hpp"
#include "systems/audio_system.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/devtool_state.hpp"
#include "systems/special_enemy_system.hpp"
#include "components/special_enemies.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_system.hpp"

#include <raylib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace hazard_detail;

namespace {

constexpr int kMaxPlayerBlackHoles = 4;
PoolManager* poolManager(flecs::world& world) {
    if (world.has<PoolManagerRef>()) {
        PoolManager* manager = world.get<PoolManagerRef>().ptr;
        if (manager)
            return manager;
    }
    return nullptr;
}
flecs::entity acquireHazardEntity(flecs::world& world, PoolType type) {
    if (PoolManager* manager = poolManager(world)) {
        return manager->acquire(type);
    }
    // Standalone tests and tools can use the deterministic spawn hooks without
    // constructing the game pool. Runtime worlds always provide PoolManagerRef.
    return world.entity();
}
int countMinesOwnedBy(flecs::world& world, HazardOwner owner) {
    int count = 0;
    world.query_builder<const MineHazard>().with<ActiveTag>().build().each([&](flecs::entity, const MineHazard& mine) {
        if (mine.owner == owner)
            ++count;
    });
    return count;
}
int mineCapFor(HazardOwner owner) {
    const auto& cfg = gDataRegistry.getHazards();
    switch (owner) {
    case HazardOwner::Enemy:
        return cfg.enemyMineMaxCount;
    default:
        return cfg.bossMineMaxCount;
    }
}
uint32_t& mineReservationsFor(HazardSystemState& state, HazardOwner owner) {
    switch (owner) {
    case HazardOwner::Enemy:
        return state.enemyMineReservationsThisFrame;
    default:
        return state.bossMineReservationsThisFrame;
    }
}
// Mines still free under an owner's cap, counting same-tick deferred spawns.
int mineCapacityLeft(flecs::world& world, HazardOwner owner) {
    HazardSystemState& state = hazardState(world);
    const uint32_t reserved = world.is_deferred() ? mineReservationsFor(state, owner) : 0;
    return mineCapFor(owner) - countMinesOwnedBy(world, owner) - static_cast<int>(reserved);
}
// Per-mine overrides for the boss mine ring; lengths are in unscaled units.
struct MineOverrides {
    float lifetime = 0.f, sensorRadius = 0.f, armingSeconds = 0.f;
};

} // namespace

namespace hazard_detail {

int threatLevelNow() {
    return gSpawnDirector.threatLevel();
}
// Live asteroid cap: ramps with threat level, never above the configured/pool maximum.
int asteroidCap() {
    const auto& cfg = gDataRegistry.getHazards();
    const int ramped = cfg.asteroidStartCount + static_cast<int>(cfg.asteroidCountPerLevel *
                                                                 static_cast<float>(std::max(0, threatLevelNow() - 1)));
    return std::min({kMaxAsteroids, cfg.asteroidMaxCount, ramped});
}
void releaseHazardEntity(flecs::world& world, flecs::entity entity, PoolType type) {
    if (!entity.is_alive())
        return;
    if (PoolManager* manager = poolManager(world)) {
        manager->release(entity, type);
    } else {
        entity.destruct();
    }
}
int countActiveHazards(flecs::world& world, PoolType type) {
    int count = 0;
    if (type == PoolType::Asteroid) {
        world.query_builder<>().with<AsteroidHazard>().with<ActiveTag>().build().each([&](flecs::entity) { ++count; });
    } else if (type == PoolType::Mine) {
        world.query_builder<>().with<MineHazard>().with<ActiveTag>().build().each([&](flecs::entity) { ++count; });
    } else if (type == PoolType::BlackHole) {
        world.query_builder<>().with<BlackHoleHazard>().with<ActiveTag>().build().each([&](flecs::entity) { ++count; });
    }
    return count;
}
int countBlackHolesOwnedBy(flecs::world& world, HazardOwner owner) {
    int count = 0;
    world.query_builder<const BlackHoleHazard>().with<ActiveTag>().build().each(
        [&](flecs::entity, const BlackHoleHazard& hole) {
            if (hole.owner == owner)
                ++count;
        });
    return count;
}
flecs::entity spawnAsteroidInternal(flecs::world& world, float x, float y, float directionRadians, float speed) {
    HazardSystemState& state = hazardState(world);
    const uint32_t reservations = world.is_deferred() ? state.asteroidReservationsThisFrame : 0;
    if (countActiveHazards(world, PoolType::Asteroid) + static_cast<int>(reservations) >= kMaxAsteroids)
        return flecs::entity{};
    flecs::entity asteroid = acquireHazardEntity(world, PoolType::Asteroid);
    if (!asteroid.is_valid())
        return asteroid;
    const float safeSpeed = std::clamp(speed, 0.f, 180.f * gDataRegistry.worldSpeedScale());
    AsteroidHazard rock{};
    rock.damage = gDataRegistry.getHazards().asteroidDamage;
    asteroid.add<HazardTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({x, y})
        .set<MotionSegmentComponent>({})
        .set<VelocityComponent>({std::cos(directionRadians) * safeSpeed, std::sin(directionRadians) * safeSpeed})
        .set<HitboxComponent>({randomRange(state, gDataRegistry.getHazards().asteroidRadiusMin,
                                           gDataRegistry.getHazards().asteroidRadiusMax) *
                               gDataRegistry.worldSizeScale()})
        .set<AsteroidHazard>(rock);
    if (world.is_deferred())
        ++state.asteroidReservationsThisFrame;
    return asteroid;
}
flecs::entity spawnBlackHoleInternal(flecs::world& world, float x, float y) {
    HazardSystemState& state = hazardState(world);
    const uint32_t reservations = world.is_deferred() ? state.blackHoleReservationsThisFrame : 0;
    // Player holes have their own cap and must not crowd out the ambient ones.
    if (countBlackHolesOwnedBy(world, HazardOwner::Environment) + static_cast<int>(reservations) >=
        gDataRegistry.getHazards().blackHoleMaxCount)
        return flecs::entity{};
    flecs::entity blackHole = acquireHazardEntity(world, PoolType::BlackHole);
    if (!blackHole.is_valid())
        return blackHole;
    BlackHoleHazard hole{};
    hole.blastDamage = gDataRegistry.getHazards().blackHoleDamage;
    const float unit = gDataRegistry.worldSizeScale();
    hole.initialPullRadius *= unit;
    hole.maximumPullRadius *= unit;
    hole.blastRadius *= unit;
    hole.maximumPullAcceleration *= gDataRegistry.worldSpeedScale();
    blackHole.add<HazardTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({x, y})
        .set<VelocityComponent>({})
        .set<HitboxComponent>({24.f * unit})
        .set<BlackHoleHazard>(hole);
    if (world.is_deferred())
        ++state.blackHoleReservationsThisFrame;
    return blackHole;
}

} // namespace hazard_detail

namespace {

flecs::entity spawnMineInternal(flecs::world& world, HazardOwner owner, flecs::entity ownerEntity, float x, float y,
                                float directionRadians, float speed, const MineOverrides* overrides = nullptr) {
    HazardSystemState& state = hazardState(world);
    if (mineCapacityLeft(world, owner) <= 0)
        return flecs::entity{};
    flecs::entity mineEntity = acquireHazardEntity(world, PoolType::Mine);
    if (!mineEntity.is_valid())
        return mineEntity;

    MineHazard mine{};
    mine.owner = owner;
    mine.ownerEntityId = ownerEntity.is_valid() ? ownerEntity.id() : 0;
    const auto& tuning = gDataRegistry.getHazards();
    if (owner == HazardOwner::Enemy) {
        mine.lifetimeRemaining = tuning.enemyMineLifetime;
        mine.armingSeconds = tuning.enemyMineArmingSeconds;
        mine.warningSeconds = tuning.enemyMineWarningSeconds;
        mine.warningRemaining = 0.f;
        mine.sensorRadius = tuning.enemyMineSensorRadius;
        mine.blastRadius = tuning.enemyMineBlastRadius;
        mine.damage = tuning.enemyMineDamage;
    } else {
        mine.lifetimeRemaining = tuning.bossMineLifetime;
        mine.armingSeconds = tuning.bossMineArmingSeconds;
        mine.warningSeconds = tuning.bossMineWarningSeconds;
        mine.warningRemaining = 0.f;
        mine.sensorRadius = tuning.bossMineSensorRadius;
        mine.blastRadius = tuning.bossMineBlastRadius;
        mine.damage = tuning.bossMineDamage;
    }
    if (overrides) {
        if (overrides->lifetime > 0.f)
            mine.lifetimeRemaining = overrides->lifetime;
        if (overrides->sensorRadius > 0.f)
            mine.sensorRadius = overrides->sensorRadius;
        if (overrides->armingSeconds > 0.f)
            mine.armingSeconds = overrides->armingSeconds;
    }
    const float unit = gDataRegistry.worldSizeScale();
    mine.sensorRadius *= unit;
    mine.blastRadius *= unit;
    const float safeSpeed = std::clamp(speed, 0.f, 100.f * gDataRegistry.worldSpeedScale());
    mineEntity.add<HazardTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({x, y})
        .set<VelocityComponent>({std::cos(directionRadians) * safeSpeed, std::sin(directionRadians) * safeSpeed})
        .set<HitboxComponent>({9.f * unit})
        .set<MineHazard>(mine);
    if (world.is_deferred())
        ++mineReservationsFor(state, owner);
    return mineEntity;
}
flecs::entity spawnPlayerBlackHoleInternal(flecs::world& world, float x, float y, const PlayerBlackHoleSpec& spec) {
    HazardSystemState& state = hazardState(world);
    const uint32_t reservations = world.is_deferred() ? state.playerBlackHoleReservationsThisFrame : 0;
    if (countBlackHolesOwnedBy(world, HazardOwner::Player) + static_cast<int>(reservations) >= kMaxPlayerBlackHoles)
        return flecs::entity{};
    flecs::entity blackHole = acquireHazardEntity(world, PoolType::BlackHole);
    if (!blackHole.is_valid())
        return blackHole;

    const auto& cfg = gDataRegistry.getBulletEffectDefaults();
    const float unit = gDataRegistry.worldSizeScale() * std::max(.1f, spec.sizeScale);
    BlackHoleHazard hole{};
    hole.owner = HazardOwner::Player;
    hole.ultimate = spec.sizeScale > 1.2f;
    hole.blastDamage = spec.damage;
    hole.perObjectBonus = spec.perObjectBonus;
    hole.maxBonus = spec.maxBonus;
    hole.bossPullFactor = cfg.blackHoleBossPullFactor;
    hole.growthSeconds = cfg.blackHoleGrowthSeconds;
    hole.warningSeconds = cfg.blackHoleWarningSeconds;
    hole.initialPullRadius = cfg.blackHoleInitialRadius * unit;
    hole.maximumPullRadius = cfg.blackHoleMaxRadius * unit;
    hole.blastRadius = cfg.blackHoleBlastRadius * unit;
    hole.maximumPullAcceleration = cfg.blackHoleAcceleration * gDataRegistry.worldSpeedScale();
    blackHole.add<HazardTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({x, y})
        .set<VelocityComponent>({})
        .set<HitboxComponent>({24.f * unit})
        .set<BlackHoleHazard>(hole);
    if (world.is_deferred())
        ++state.playerBlackHoleReservationsThisFrame;
    return blackHole;
}

} // namespace

void ResetHazardsForNewRun(flecs::world& world) {
    uint64_t seed = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    if (seed == 0)
        seed = UINT64_C(0x7A4D9E31C2865B0F);
    ResetHazardsForNewRun(world, seed);
}

void ResetHazardsForNewRun(flecs::world& world, uint64_t seed) {
    const bool ownsDeferral = !world.is_deferred();
    if (ownsDeferral)
        world.defer_begin();

    HazardSystemState reset{};
    reset.randomState = seed ? seed : 0x7A4D9E31C2865B0FULL;
    reset.asteroidSpawnRemaining = gDataRegistry.getHazards().asteroidFirstDelay;
    reset.blackHoleSpawnRemaining = gDataRegistry.getHazards().blackHoleFirstDelay;
    world.set<HazardSystemState>(reset);
    world.set<SpecialEnemyWorld>({});
    world.query_builder<PoisonExposure>().build().each(
        [](flecs::entity e, PoisonExposure&) { e.remove<PoisonExposure>(); });

    struct ActiveHazardToRelease {
        flecs::entity entity;
        PoolType type;
    };
    std::vector<ActiveHazardToRelease> activeHazards;
    world.query_builder<>().with<HazardTag>().with<ActiveTag>().build().each([&](flecs::entity entity) {
        if (entity.has<AsteroidHazard>())
            activeHazards.push_back({entity, PoolType::Asteroid});
        else if (entity.has<MineHazard>())
            activeHazards.push_back({entity, PoolType::Mine});
        else if (entity.has<BlackHoleHazard>())
            activeHazards.push_back({entity, PoolType::BlackHole});
    });
    for (const ActiveHazardToRelease& hazard : activeHazards)
        releaseHazardEntity(world, hazard.entity, hazard.type);
    world.query_builder<>().with<HazardMotionState>().build().each([](flecs::entity entity) {
        entity.remove<HazardSlowEffect>();
        entity.remove<HazardMotionState>();
    });
    world.query_builder<>().with<HazardPickupDrift>().build().each([](flecs::entity entity) {
        entity.remove<HazardPickupDrift>();
        entity.remove<HazardSlowEffect>();
        entity.remove<HazardMotionState>();
        entity.remove<VelocityComponent>();
    });
    world.query_builder<>().with<HazardSlowEffect>().build().each(
        [](flecs::entity entity) { entity.remove<HazardSlowEffect>(); });
    world.query_builder<>().with<CooldownSlowEffect>().build().each(
        [](flecs::entity entity) { entity.remove<CooldownSlowEffect>(); });

    if (ownsDeferral)
        world.defer_end();
}
flecs::entity SpawnAsteroid(flecs::world& world, float x, float y, float directionRadians, float speed) {
    if (!canMutateThisFrame(world))
        return flecs::entity{};
    return spawnAsteroidInternal(world, x, y, directionRadians, speed);
}

int GetAsteroidCap() {
    return hazard_detail::asteroidCap();
}

flecs::entity SpawnBossMine(flecs::world& world, flecs::entity owner, float x, float y, float directionRadians,
                            float speed) {
    if (!canMutateThisFrame(world))
        return flecs::entity{};
    return spawnMineInternal(world, HazardOwner::Boss, owner, x, y, directionRadians, speed);
}

flecs::entity SpawnPlayerBlackHole(flecs::world& world, float x, float y, const PlayerBlackHoleSpec& spec) {
    if (!canMutateThisFrame(world))
        return flecs::entity{};
    return spawnPlayerBlackHoleInternal(world, x, y, spec);
}

flecs::entity SpawnEnemyMine(flecs::world& world, flecs::entity owner, float x, float y) {
    if (!canMutateThisFrame(world))
        return flecs::entity{};
    return spawnMineInternal(world, HazardOwner::Enemy, owner, x, y, 0.f, 0.f);
}

#ifdef SPACEVIVOR_DEVTOOL
flecs::entity SpawnEnvironmentBlackHole(flecs::world& world, float x, float y) {
    if (!canMutateThisFrame(world))
        return flecs::entity{};
    return spawnBlackHoleInternal(world, x, y);
}
#endif

int SpawnBossMineRing(flecs::world& world, flecs::entity owner, float centerX, float centerY,
                      const BossMineRingSpec& spec) {
    if (!canMutateThisFrame(world) || spec.rings <= 0)
        return 0;
    HazardSystemState& state = hazardState(world);
    const float unit = gDataRegistry.worldSizeScale();

    // The innermost ring sits just outside the camera so the player cannot see it
    // until they move toward it.
    const auto& view = gCameraState;
    const float zoom =
        view.initialized ? std::max(.01f, view.camera.zoom) : std::max(.01f, gDataRegistry.getCamera().zoom);
    const float halfW = (view.initialized ? view.baseWidth : gDataRegistry.getCamera().baseWidth) * .5f / zoom;
    const float halfH = (view.initialized ? view.baseHeight : gDataRegistry.getCamera().baseHeight) * .5f / zoom;
    const float innerRadius = std::hypot(halfW, halfH) + spec.margin * unit;

    // Neighbouring sensors must overlap enough that a ship cannot slip between them.
    const float sensor = spec.sensorRadius * unit;
    float playerHitboxRadius = gDataRegistry.getPlayer().hitboxRadius;
    world.query_builder<const HitboxComponent>().with<PlayerTag>().build().each(
        [&](const HitboxComponent& hb) { playerHitboxRadius = hb.radius; });
    const float spacing = std::max(1.f, spec.spacingFactor * 2.f * (sensor + playerHitboxRadius));

    // All-or-nothing: a half-built ring leaves a gap, which is not the skill.
    // If two rings do not fit under the cap, fall back to fewer.
    int rings = spec.rings;
    std::vector<int> counts;
    for (; rings >= 1; --rings) {
        counts.clear();
        int total = 0;
        for (int ring = 0; ring < rings; ++ring) {
            const float radius = innerRadius + static_cast<float>(ring) * spec.ringGap * unit;
            counts.push_back(std::max(3, static_cast<int>(std::ceil(kTwoPi * radius / spacing))));
            total += counts.back();
        }
        if (total <= mineCapacityLeft(world, HazardOwner::Boss))
            break;
    }
    if (rings < 1)
        return 0;

    MineOverrides overrides;
    overrides.lifetime = spec.lifetime;
    overrides.sensorRadius = spec.sensorRadius;
    overrides.armingSeconds = spec.armingSeconds;

    const float startAngle = randF(state.randomState) * kTwoPi;
    int spawned = 0;
    for (int ring = 0; ring < rings; ++ring) {
        const int count = counts[static_cast<size_t>(ring)];
        const float radius = innerRadius + static_cast<float>(ring) * spec.ringGap * unit;
        // Stagger the rings by half a step so the outer ring covers the inner one's seams.
        const float offset = startAngle + ((ring % 2) != 0 ? kPI / static_cast<float>(count) : 0.f);
        for (int i = 0; i < count; ++i) {
            const float angle = offset + kTwoPi * static_cast<float>(i) / static_cast<float>(count);
            if (spawnMineInternal(world, HazardOwner::Boss, owner, centerX + std::cos(angle) * radius,
                                  centerY + std::sin(angle) * radius, 0.f, 0.f, &overrides)
                    .is_valid())
                ++spawned;
        }
    }
    return spawned;
}

