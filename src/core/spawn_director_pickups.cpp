#include "core/spawn_director.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "render/sprite_renderer.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "core/xorshift64.hpp"

void SpawnDirector::doSpawnHealthPickup() {
    const auto& cfg = dataRegistry_->getHealthPickup();

    float sx, sy;
    pickSpawnPoint(sx, sy);

    auto e = gPoolManager.acquire(PoolType::HealthPickup);
    if (!e.is_valid())
        return;
    e.add<ActiveTag>()
        .set<TransformComponent>({sx, sy})
        .set<HitboxComponent>({cfg.hitboxRadius})
        .set<HealthPickupData>({cfg.healAmount})
        .set<RenderComponent>({cfg.size, 0, 220, 180, 255})
        .set<SpriteComponent>({(uint8_t)SpriteType::HealthPickup});
    if (cfg.lifetime > 0.f)
        e.set<PickupLifetime>({cfg.lifetime});
}

#ifdef SPACEVIVOR_DEVTOOL
void SpawnDirector::spawnHealthPickupForDebug() {
    if (world_ && dataRegistry_)
        doSpawnHealthPickup();
}

void SpawnDirector::spawnMagnetBoostForDebug() {
    if (world_ && dataRegistry_)
        doSpawnMagnetBoost();
}
#endif

void SpawnDirector::tickHealthPickups(float dt, int activeHealthCount) {
    const auto& cfg = dataRegistry_->getHealthPickup();
    if (activeHealthCount >= cfg.maxCount)
        return;

    hpWaitTimer_ -= dt;
    if (hpWaitTimer_ > 0.f)
        return;

    float roll = randF(rng_);
    if (roll < cfg.probability) {
        doSpawnHealthPickup();
    }
    hpWaitTarget_ = (cfg.waitMin + randF(rng_) * (cfg.waitMax - cfg.waitMin)) * gUpgradeBonuses.hpDropRateMult;
    hpWaitTimer_ = hpWaitTarget_;
}

void SpawnDirector::doSpawnMagnetBoost() {
    const auto& cfg = dataRegistry_->getMagnetBoost();

    float sx, sy;
    pickSpawnPoint(sx, sy);

    auto e = gPoolManager.acquire(PoolType::MagnetBoost);
    if (!e.is_valid())
        return;
    e.add<ActiveTag>()
        .set<TransformComponent>({sx, sy})
        .set<HitboxComponent>({cfg.hitboxRadius})
        .set<RenderComponent>({cfg.size, 255, 230, 0, 255})
        .set<SpriteComponent>({(uint8_t)SpriteType::Magnet});
    if (cfg.lifetime > 0.f)
        e.set<PickupLifetime>({cfg.lifetime});
}

void SpawnDirector::tickMagnetBoosts(float dt, int activeGemCount, int activeMagnetCount) {
    const auto& cfg = dataRegistry_->getMagnetBoost();
    if (activeMagnetCount >= cfg.maxCount)
        return;

    if (mbCooldownTimer_ > 0.f) {
        mbCooldownTimer_ -= dt;
        if (mbCooldownTimer_ > 0.f)
            return;
        mbThresholdMet_ = false;
        mbWaitTimer_ = 0.f;
    }

    if (!mbThresholdMet_) {
        if (activeGemCount > cfg.gemThreshold) {
            mbThresholdMet_ = true;
            mbWaitTarget_ = cfg.waitMin + randF(rng_) * (cfg.waitMax - cfg.waitMin);
            mbWaitTimer_ = mbWaitTarget_;
        }
        return;
    }

    mbWaitTimer_ -= dt;
    if (mbWaitTimer_ > 0.f)
        return;

    if (activeGemCount > cfg.gemThreshold) {
        doSpawnMagnetBoost();
        mbCooldownTimer_ = cfg.postSpawnDelay;
        mbThresholdMet_ = false;
        mbWaitTimer_ = 0.f;
    } else {
        mbThresholdMet_ = false;
    }
}
