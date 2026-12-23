#include "core/pool_manager.hpp"
#include "components/special_enemies.hpp"

// Components needed for pre-warming each pool type.
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/boss_abilities.hpp"
#include "components/collector.hpp"
#include "components/bullet_effects.hpp"
#include "components/hazards.hpp"
#include "components/vfx.hpp"

PoolManager gPoolManager;

void PoolManager::init(flecs::world& world) {
    world.component<CollectorState>();
    world.component<BossCollectorState>();
    world_ = &world;
    acquireFailures_ = 0;
    for (int i = 0; i < (int)PoolType::COUNT; ++i) {
        free_[i].clear();
        inFree_[i].clear();
#ifdef SPACEVIVOR_DEVTOOL
        directLive_[i].clear();
        owned_[i].clear();
#endif
    }
    prewarm(PoolType::Enemy, POOL_SIZE_ENEMY);
    prewarm(PoolType::Bullet, POOL_SIZE_BULLET);
    prewarm(PoolType::Gem, POOL_SIZE_GEM);
    prewarm(PoolType::HealthPickup, POOL_SIZE_HEALTHPICKUP);
    prewarm(PoolType::MagnetBoost, POOL_SIZE_MAGNETBOOST);
    prewarm(PoolType::DamageText, POOL_SIZE_DAMAGETEXT);
    prewarm(PoolType::Asteroid, POOL_SIZE_ASTEROID);
    prewarm(PoolType::Mine, POOL_SIZE_MINE);
    prewarm(PoolType::BlackHole, POOL_SIZE_BLACKHOLE);
}

flecs::entity PoolManager::makeEntity(PoolType type) {
    flecs::entity e;

    switch (type) {
    case PoolType::Enemy:
        e = world_->entity()
                .add<EnemyTag>()
                .set<TransformComponent>({})
                .set<VelocityComponent>({})
                .set<MotionSegmentComponent>({})
                .set<HPComponent>({})
                .set<HitboxComponent>({})
                .add<SeparationForceComponent>()
                .set<AIState>({})
                .set<EnemyMutationState>({})
                .set<RenderComponent>({})
                .set<SpriteComponent>({});
        break;

    case PoolType::Bullet:
        e = world_->entity()
                .add<BulletTag>()
                .set<TransformComponent>({})
                .set<VelocityComponent>({})
                .set<MotionSegmentComponent>({})
                .set<BulletComponent>({})
                .set<HitboxComponent>({})
                .set<RenderComponent>({})
                .set<SpriteComponent>({});
        break;

    case PoolType::Gem:
        e = world_->entity()
                .add<GemTag>()
                .set<TransformComponent>({})
                .set<VelocityComponent>({})
                .set<HitboxComponent>({5.f})
                .set<GemData>({})
                .set<RenderComponent>({})
                .set<SpriteComponent>({});
        break;

    case PoolType::HealthPickup:
        e = world_->entity()
                .add<HealthPickupTag>()
                .set<TransformComponent>({})
                .set<HitboxComponent>({8.f})
                .set<HealthPickupData>({})
                .set<RenderComponent>({8.f, 0, 220, 180, 255})
                .set<SpriteComponent>({});
        break;

    case PoolType::MagnetBoost:
        e = world_->entity()
                .add<MagnetBoostTag>()
                .set<TransformComponent>({})
                .set<HitboxComponent>({8.f})
                .set<RenderComponent>({8.f, 255, 230, 0, 255})
                .set<SpriteComponent>({});
        break;

    case PoolType::DamageText:
        e = world_->entity().add<DamageTextTag>().set<TransformComponent>({}).set<DamageTextData>({});
        break;

    case PoolType::Asteroid:
        e = world_->entity()
                .add<HazardTag>()
                .set<TransformComponent>({})
                .set<VelocityComponent>({})
                .set<HitboxComponent>({18.f})
                .set<AsteroidHazard>({});
        break;

    case PoolType::Mine:
        e = world_->entity()
                .add<HazardTag>()
                .set<TransformComponent>({})
                .set<VelocityComponent>({})
                .set<HitboxComponent>({9.f})
                .set<MineHazard>({});
        break;

    case PoolType::BlackHole:
        e = world_->entity()
                .add<HazardTag>()
                .set<TransformComponent>({})
                .set<VelocityComponent>({})
                .set<HitboxComponent>({24.f})
                .set<BlackHoleHazard>({});
        break;

    default:
        break;
    }

    return e;
}

void PoolManager::prewarm(PoolType type, int count) {
    const size_t idx = static_cast<size_t>(type);
    free_[idx].reserve(count);
    inFree_[idx].reserve(count);
    total_[idx] = count;

    for (int i = 0; i < count; ++i) {
        flecs::entity e = makeEntity(type);
        free_[idx].push_back(e);
        const uint32_t entIdx = static_cast<uint32_t>(e.id());
        if (entIdx >= inFree_[idx].size()) {
            inFree_[idx].resize(entIdx + 1, 0);
        }
        inFree_[idx][entIdx] = 1;
#ifdef SPACEVIVOR_DEVTOOL
        if (entIdx >= owned_[idx].size())
            owned_[idx].resize(entIdx + 1, 0);
        owned_[idx][entIdx] = 1;
#endif
    }
}

flecs::entity PoolManager::acquire(PoolType type) {
    const size_t idx = static_cast<size_t>(type);
    if (available(type) <= 0) {
        ++acquireFailures_;
        return flecs::entity{};
    }

#ifdef SPACEVIVOR_DEVTOOL
    if (directMode_) {
        flecs::entity created = makeEntity(type);
        directLive_[idx].insert(created.id());
        ++directCreated_;
        return created;
    }
#endif

    flecs::entity e = free_[idx].back();
    free_[idx].pop_back();
    const uint32_t entIdx = static_cast<uint32_t>(e.id());
    if (entIdx < inFree_[idx].size()) {
        inFree_[idx][entIdx] = 0;
    }
    resetForAcquire(type, e);
    return e;
}

void PoolManager::release(flecs::entity e, PoolType type) {
    const size_t idx = static_cast<size_t>(type);
    const uint32_t entIdx = static_cast<uint32_t>(e.id());
#ifdef SPACEVIVOR_DEVTOOL
    if (!e.is_alive())
        return;
    if (directLive_[idx].erase(e.id()) > 0) {
        ++directDestroyed_;
        if (type == PoolType::Enemy) {
            if (const auto* collector = e.try_get<CollectorState>())
                for (auto id : collector->gems)
                    release(e.world().entity(id), PoolType::Gem);
        }
        e.destruct();
        return;
    }
    // A deferred destroy leaves the entity alive until the merge, so a repeat lands here.
    if (entIdx >= owned_[idx].size() || !owned_[idx][entIdx])
        return;
#endif
    if (entIdx >= inFree_[idx].size()) {
        inFree_[idx].resize(entIdx + 1, 0);
    }
    if (inFree_[idx][entIdx])
        return;
    inFree_[idx][entIdx] = 1;

    e.remove<ActiveTag>();
    if (auto* segment = e.try_get_mut<MotionSegmentComponent>())
        *segment = {};
    e.remove<HazardMotionState>();
    e.remove<HazardSlowEffect>();
    e.remove<HazardPickupDrift>();
    e.remove<HazardKillOutcome>();
    e.remove<ContactDamageScale>();
    e.remove<PoisonExposure>();

    switch (type) {
    case PoolType::Enemy: {
        e.remove<SpecialEnemyState>();
        if (auto* collector = e.try_get_mut<CollectorState>()) {
            for (auto id : collector->gems)
                release(e.world().entity(id), PoolType::Gem);
            collector->gems.clear();
        }
        e.remove<CollectorState>();
        e.remove<BossCollectorState>();
        e.remove<DevToolSpawnTag>();
        e.remove<ContactDamageScale>();
        e.set<TransformComponent>({});
        e.set<VelocityComponent>({});
        // ActiveTag stays until the merge, so later systems of this step still see the slot,
        // now at the origin. At 0 HP their "skip the dead" tests drop it (weapon targeting
        // used to aim at it). Every acquire writes its own HP.
        HPComponent spent{};
        spent.current = 0.f;
        e.set<HPComponent>(spent);
        e.set<HitboxComponent>({});
        e.add<SeparationForceComponent>();
        e.set<AIState>({});
        e.set<EnemyMutationState>({});
        if (auto* f = e.try_get_mut<FlashComponent>())
            f->timer = 0.f;
        e.set<RenderComponent>({0.f, 0, 0, 0, 0});
        e.set<SpriteComponent>({});
        break;
    }

    case PoolType::Bullet:
        e.set<TransformComponent>({});
        e.set<VelocityComponent>({});
        e.set<BulletComponent>({});
        e.set<HitboxComponent>({});
        e.set<RenderComponent>({0.f, 0, 0, 0, 0});
        e.set<SpriteComponent>({});
        break;

    case PoolType::Gem: {
        e.remove<MagnetizedTag>();
        e.set<TransformComponent>({});
        e.set<VelocityComponent>({});
        e.set<HitboxComponent>({5.f});
        // ActiveTag stays until the merge, so later systems of this step still see the gem.
        // A lifetime of 0 is what CollectorCombat tests before it takes one. Every acquire
        // writes a fresh GemData.
        GemData spent{};
        spent.lifetime = 0.f;
        e.set<GemData>(spent);
        e.set<RenderComponent>({0.f, 0, 0, 0, 0});
        e.set<SpriteComponent>({});
        break;
    }

    case PoolType::HealthPickup:
        e.remove<PickupLifetime>();
        e.remove<VelocityComponent>();
        e.set<TransformComponent>({});
        e.set<HitboxComponent>({8.f});
        e.set<HealthPickupData>({});
        e.set<RenderComponent>({0.f, 0, 0, 0, 0});
        e.set<SpriteComponent>({});
        break;

    case PoolType::MagnetBoost:
        e.remove<PickupLifetime>();
        e.remove<VelocityComponent>();
        e.set<TransformComponent>({});
        e.set<HitboxComponent>({8.f});
        e.set<RenderComponent>({0.f, 0, 0, 0, 0});
        e.set<SpriteComponent>({});
        break;

    case PoolType::DamageText:
        e.set<TransformComponent>({});
        e.set<DamageTextData>({});
        break;

    case PoolType::Asteroid:
        e.set<TransformComponent>({});
        e.set<VelocityComponent>({});
        e.set<HitboxComponent>({18.f});
        e.set<AsteroidHazard>({});
        break;

    case PoolType::Mine:
        e.set<TransformComponent>({});
        e.set<VelocityComponent>({});
        e.set<HitboxComponent>({9.f});
        e.set<MineHazard>({});
        break;

    case PoolType::BlackHole:
        e.set<TransformComponent>({});
        e.set<VelocityComponent>({});
        e.set<HitboxComponent>({24.f});
        e.set<BlackHoleHazard>({});
        break;

    default:
        break;
    }

    free_[idx].push_back(e);
}

int PoolManager::available(PoolType type) const {
    const size_t idx = static_cast<size_t>(type);
    int idle = static_cast<int>(free_[idx].size());
#ifdef SPACEVIVOR_DEVTOOL
    idle -= static_cast<int>(directLive_[idx].size()); // both modes share one capacity
#endif
    return idle;
}

int PoolManager::total(PoolType type) const {
    return total_[static_cast<size_t>(type)];
}

void PoolManager::resetForAcquire(PoolType type, flecs::entity e) {
    if (e.has<PoisonExposure>())
        e.remove<PoisonExposure>();
    if (e.has<HazardMotionState>())
        e.remove<HazardMotionState>();
    if (e.has<HazardSlowEffect>())
        e.remove<HazardSlowEffect>();
    if (e.has<HazardPickupDrift>())
        e.remove<HazardPickupDrift>();
    if (e.has<HazardKillOutcome>())
        e.remove<HazardKillOutcome>();
    if (e.has<ContactDamageScale>())
        e.remove<ContactDamageScale>();
    switch (type) {
    case PoolType::Enemy:
        // Structural/transient state must never leak across pooled lifetimes.
        if (e.has<SpecialEnemyState>())
            e.remove<SpecialEnemyState>();
        // DeadTag and FlashComponent are added dynamically by combat/VFX paths;
        // keeping either would make a recycled enemy start dead or flashing.
        if (e.has<DevToolSpawnTag>())
            e.remove<DevToolSpawnTag>();
        if (e.has<HollowTag>())
            e.remove<HollowTag>();
        if (e.has<BossTag>())
            e.remove<BossTag>();
        if (e.has<DeadTag>())
            e.remove<DeadTag>();
        if (e.has<FlashComponent>())
            e.remove<FlashComponent>();
        e.set<EnemyMutationState>({});
        break;

    case PoolType::Bullet:
        if (!e.has<BulletTag>())
            e.add<BulletTag>();
        if (e.has<EnemyBulletTag>())
            e.remove<EnemyBulletTag>();
        if (e.has<SprayBulletData>())
            e.remove<SprayBulletData>();
        if (e.has<PierceData>())
            e.remove<PierceData>();
        if (e.has<RicochetData>())
            e.remove<RicochetData>();
        if (e.has<AOEData>())
            e.remove<AOEData>();
        if (e.has<BlackHoleBulletData>())
            e.remove<BlackHoleBulletData>();
        if (e.has<DecoyData>())
            e.remove<DecoyData>();
        if (e.has<DecoyEntityTag>())
            e.remove<DecoyEntityTag>();
        if (e.has<CriticalHitData>())
            e.remove<CriticalHitData>();
        break;

    case PoolType::Asteroid:
        e.add<HazardTag>();
        e.set<AsteroidHazard>({});
        break;

    case PoolType::Mine:
        e.add<HazardTag>();
        e.set<MineHazard>({});
        break;

    case PoolType::BlackHole:
        e.add<HazardTag>();
        e.set<BlackHoleHazard>({});
        break;

    default:
        break;
    }
}
