#include "systems/pickup_system.hpp"
#include "systems/ability_effects.hpp"
#include "systems/weapon_system.hpp" // for GiveWeapon()
#include "systems/upgrade_hud_system.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/rendering.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "systems/audio_system.hpp"
#include "systems/vfx_cue.hpp"

#include <algorithm>
#include <memory>
#include <vector>
#include <iostream>

void RegisterPickupSystem(flecs::world& world) {
    flecs::query<const TransformComponent, const HitboxComponent, HPComponent> qPlayer =
        world.query_builder<const TransformComponent, const HitboxComponent, HPComponent>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, const HitboxComponent, const HealthPickupData> qHealth =
        world.query_builder<const TransformComponent, const HitboxComponent, const HealthPickupData>()
            .with<HealthPickupTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, const HitboxComponent> qMagnet =
        world.query_builder<const TransformComponent, const HitboxComponent>()
            .with<MagnetBoostTag>()
            .with<ActiveTag>()
            .build();

    // Gem query used by MagnetBoost effect: attach MagnetizedTag so GemMagnetSystem handles smooth fly-in.
    flecs::query<const GemTag> qGems = world.query_builder<const GemTag>().with<ActiveTag>().build();

    flecs::query<PickupLifetime> qExpiring = world.query_builder<PickupLifetime>().with<ActiveTag>().build();

    world.system("PickupSystem")
        .kind(PhaseCombat)
        .run([qPlayer, qHealth, qMagnet, qGems, qExpiring](flecs::iter& it) {
            // Read per run, not at registration: a hot reload can change it.
            const float pickupCollectionRadius = gDataRegistry.getPlayer().pickupCollectionRadius;
            // Uncollected kits and magnets expire, so a stockpile cannot build up.
            const float dt = IsTimeFrozen(it.world()) ? 0.f : it.delta_time(); // lifetimes wait
            qExpiring.each([dt](flecs::entity e, PickupLifetime& life) {
                life.remaining -= dt;
                if (life.remaining > 0.f)
                    return;
                if (e.has<HealthPickupTag>())
                    gPoolManager.release(e, PoolType::HealthPickup);
                else if (e.has<MagnetBoostTag>())
                    gPoolManager.release(e, PoolType::MagnetBoost);
            });

            float px = 0.f, py = 0.f;
            flecs::entity playerEntity;
            HPComponent* pHp = nullptr;
            bool playerAlive = false;

            qPlayer.each(
                [&](flecs::entity player, const TransformComponent& pt, const HitboxComponent&, HPComponent& hp) {
                    if (hp.current <= 0.f)
                        return;
                    playerEntity = player;
                    px = pt.x;
                    py = pt.y;
                    pHp = &hp;
                    playerAlive = true;
                });
            if (!playerAlive)
                return;

            // A pickup released by the expiry pass above keeps ActiveTag until the merge, and the
            // pool has already moved it to the origin. Its lifetime still reads as run out.
            const auto expired = [](flecs::entity e) {
                const PickupLifetime* life = e.try_get<PickupLifetime>();
                return life && life->remaining <= 0.f;
            };

            // Health pickup collection: direct overlap heals and releases the pickup.
            qHealth.each([&](flecs::entity e, const TransformComponent& ht, const HitboxComponent& hhb,
                             const HealthPickupData& hpd) {
                if (expired(e))
                    return;
                float dx = px - ht.x, dy = py - ht.y;
                float minR = pickupCollectionRadius + hhb.radius;
                if (dx * dx + dy * dy > minR * minR)
                    return;

                pHp->current = std::min(pHp->current + hpd.healAmount, pHp->max);
                EmitAudioEvent(SoundID::kHealthPickup, 1.f, px, py, 65);
                gPlayerBuffGlow.trigger(116, 239, 194);
                SpawnAbsorbCue(px, py, VfxCueLook::AbsorbHeal);
                SuppressUpgradeHUDAfterPickup(playerEntity);
                gPoolManager.release(e, PoolType::HealthPickup);
            });

            // Magnet Boost collection: attach MagnetizedTag to all active gems
            // so they smoothly accelerate toward the player over multiple frames.
            qMagnet.each([&](flecs::entity e, const TransformComponent& mt, const HitboxComponent& mhb) {
                if (expired(e))
                    return;
                float dx = px - mt.x, dy = py - mt.y;
                float minR = pickupCollectionRadius + mhb.radius;
                if (dx * dx + dy * dy > minR * minR)
                    return;

                SpawnAbsorbCue(px, py, VfxCueLook::AbsorbTeal);
                EmitAudioEvent(SoundID::kMagnetPickup, 1.f, px, py, 65);
                gPlayerBuffGlow.trigger(182, 149, 255);
                qGems.each([](flecs::entity ge, const GemTag&) { ge.add<MagnetizedTag>(); });
                SuppressUpgradeHUDAfterPickup(playerEntity);
                gPoolManager.release(e, PoolType::MagnetBoost);
            });
        });
}

// Weapon pickup lifetime and collection system.

void RegisterWeaponEntitySystem(flecs::world& world) {
    // Query: all active weapon-entity pickups on the map
    flecs::query<const TransformComponent, const HitboxComponent, WeaponPickupData> qWeapons =
        world.query_builder<const TransformComponent, const HitboxComponent, WeaponPickupData>()
            .with<WeaponEntityTag>()
            .with<ActiveTag>()
            .build();

    // Player query reused for collision + GiveWeapon
    flecs::query<const TransformComponent, const HitboxComponent, PlayerWeapons> qPlayer =
        world.query_builder<const TransformComponent, const HitboxComponent, PlayerWeapons>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    // Queue state query for deferred weapon-drop batches.
    flecs::query<WeaponQueueState> qQueue = world.query_builder<WeaponQueueState>().with<PlayerTag>().build();

    // PhaseCombat: tick lifetime + handle player collision
    world.system("WeaponEntitySystem")
        .kind(PhaseCombat)
        .run([&world, qWeapons, qPlayer, qQueue, lastActiveGroup = std::make_shared<int>(-1)](flecs::iter& it) {
            float dt = IsTimeFrozen(it.world()) ? 0.f : it.delta_time(); // lifetimes wait
            // Read per run, not at registration: a hot reload can change it.
            const float pickupCollectionRadius = gDataRegistry.getPlayer().pickupCollectionRadius;

            float px = 0.f, py = 0.f;
            flecs::entity playerEntity;
            PlayerWeapons* pWeapons = nullptr;
            qPlayer.each(
                [&](flecs::entity e, const TransformComponent& pt, const HitboxComponent&, PlayerWeapons& pw) {
                    if (const HPComponent* hp = e.try_get<HPComponent>()) {
                        if (hp->current <= 0.f)
                            return;
                    }
                    px = pt.x;
                    py = pt.y;
                    playerEntity = e;
                    pWeapons = &pw;
                });
            // Track which group was just picked (to despawn siblings after loop)
            int pickedGroup = -1;

            // collect entities to destruct, then destruct ONCE after the
            // pass. Destructs are deferred, so re-iterating the same query (old
            // two-pass approach) re-visited and re-destructed the same entities.
            std::vector<flecs::entity> toDestruct;

            qWeapons.each([&](flecs::entity e, const TransformComponent& wt, const HitboxComponent& whb,
                              WeaponPickupData& wpd) {
                // Already-picked group encountered before the pick is handled by
                // the single despawn pass below; here just skip if it's the pick group.
                if (pickedGroup >= 0 && wpd.groupId == pickedGroup) {
                    return;
                }

                // Lifetime tick
                wpd.lifetime -= dt;
                if (wpd.lifetime <= 0.f) {
                    const auto* render = e.try_get<RenderComponent>();
                    SpawnWeaponVanishCue(wt.x, wt.y, wpd.defId, (render ? render->size : whb.radius) * 2.f * 1.18f);
                    toDestruct.push_back(e);
                    return;
                }

                // Player collision check
                if (!pWeapons)
                    return;
                float dx = px - wt.x, dy = py - wt.y;
                float minR = pickupCollectionRadius + whb.radius;
                if (dx * dx + dy * dy > minR * minR)
                    return;

                // Picked! Give weapon + mark group for sibling despawn
                pickedGroup = wpd.groupId;
                const int familyId = wpd.defId;
                const uint16_t overflowBefore =
                    familyId >= 0 && familyId < kTrackedWeaponFamilies ? pWeapons->overflowDamageStacks[familyId] : 0;
                GiveWeapon(*pWeapons, wpd.defId);
                EmitAudioEvent(SoundID::kWeaponPickup, 1.f, px, py, 40);
                gPlayerBuffGlow.trigger(255, 195, 91);
                const bool gainedOverflowDamage = familyId >= 0 && familyId < kTrackedWeaponFamilies &&
                                                  pWeapons->overflowDamageStacks[familyId] > overflowBefore;
                SpawnAbsorbCue(px, py, VfxCueLook::AbsorbGold);
                if (gainedOverflowDamage) {
                    EmitAudioEvent(SoundID::kLevelUp, 0.8f, px, py, 16);
                }
                SuppressUpgradeHUDAfterPickup(playerEntity);
#ifdef _DEBUG // avoid synchronous stdio in PhaseCombat in release builds
                std::cout << "[WeaponEntity] Player picked weapon id=" << wpd.defId << " (group=" << wpd.groupId
                          << ")\n";
#endif
                // Destruct of the picked entity is handled by the group sweep below.
            });

            // Single sweep: collect every member of the picked group,
            // including siblings seen before the pick and the picked entity itself.
            if (pickedGroup >= 0) {
                qWeapons.each([&](flecs::entity e, const TransformComponent&, const HitboxComponent&,
                                  const WeaponPickupData& wpd) {
                    if (wpd.groupId == pickedGroup)
                        toDestruct.push_back(e);
                });
            }

            // Destruct each entity exactly once.
            // Dedup is needed when an entity both expires and belongs to the picked group.
            std::sort(toDestruct.begin(), toDestruct.end(),
                      [](flecs::entity a, flecs::entity b) { return a.id() < b.id(); });
            toDestruct.erase(std::unique(toDestruct.begin(), toDestruct.end(),
                                         [](flecs::entity a, flecs::entity b) { return a.id() == b.id(); }),
                             toDestruct.end());
            for (flecs::entity e : toDestruct) {
                e.remove<WeaponEntityTag>();
                e.destruct();
            }

            // Determine which weapon entities will survive on the map after this frame's destructs.
            // The destructs above stay deferred until this system ends, so the queries below still
            // see those entities: count the live weapon entities on the map that are NOT in toDestruct.
            qQueue.each([&](WeaponQueueState& wqs) {
                // A batch spawned earlier this step (a boss died in CombatSystem) is still a set of
                // deferred commands: activeGroupId names it, but no query sees its pickups before
                // the merge. Reading that empty map as "batch resolved" would release the next
                // queued batch on top of it, so a group id new to this system waits one step.
                if (wqs.activeGroupId != -1 && wqs.activeGroupId != *lastActiveGroup) {
                    *lastActiveGroup = wqs.activeGroupId;
                    return;
                }
                int remaining = 0;
                qWeapons.each(
                    [&](flecs::entity e, const TransformComponent&, const HitboxComponent&, const WeaponPickupData&) {
                        // Skip entities already destructed this frame.
                        bool willBeDestroyed = false;
                        for (const flecs::entity& d : toDestruct) {
                            if (d.id() == e.id()) {
                                willBeDestroyed = true;
                                break;
                            }
                        }
                        if (!willBeDestroyed)
                            ++remaining;
                    });

                if (remaining == 0) {
#ifdef _DEBUG
                    if (wqs.activeGroupId != -1) {
                        std::cout << "[WeaponQueue] Batch " << wqs.activeGroupId
                                  << " resolved (pending=" << wqs.pendingBatches << ")\n";
                    }
#endif
                    wqs.activeGroupId = -1;
                    if (wqs.pendingBatches > 0) {
                        --wqs.pendingBatches;
                        SpawnWeaponSet(world, 0.f, 0.f, true, &wqs);
                    }
                }
                *lastActiveGroup = wqs.activeGroupId;
            });
        });
}
