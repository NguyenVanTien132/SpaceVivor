#include "systems/gem_system.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "systems/ability_effects.hpp"
#include "systems/audio_system.hpp" // gem pickup sound
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_cue.hpp" // bounded pickup confirmation burst

#include <cmath>
#include <iostream>

// Pull gems toward the player while they are inside the magnet radius or magnetized.
void RegisterGemMagnetSystem(flecs::world& world) {
    flecs::query<const TransformComponent, const MagnetState, const HitboxComponent, const HPComponent> qPlayer =
        world.query_builder<const TransformComponent, const MagnetState, const HitboxComponent, const HPComponent>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, VelocityComponent> qGems =
        world.query_builder<const TransformComponent, VelocityComponent>().with<GemTag>().with<ActiveTag>().build();

    world.system("GemMagnetSystem").kind(PhaseMovement).run([qPlayer, qGems](flecs::iter&) {
        float px = 0;
        float py = 0;
        // Only until a living player supplies MagnetState::radius below.
        constexpr float kFallbackMagnetRadius = 192.f;
        float magnetR = kFallbackMagnetRadius;
        bool magnetOn = false; // default off; set from player state only when player alive
        qPlayer.each(
            [&](const TransformComponent& pt, const MagnetState& ms, const HitboxComponent&, const HPComponent& hp) {
                if (hp.current <= 0.f)
                    return;
                px = pt.x;
                py = pt.y;
                magnetR = ms.radius;
                magnetOn = ms.active;
            });

        const float maxSpeed = gDataRegistry.getMagnet().maxSpeed;
        const float kStallDistSq = gDataRegistry.getMagnet().stallDistSqThreshold;
        const float kEasingMin = gDataRegistry.getMagnet().easingMinSpeedFraction;
        const float kEasingAccel = gDataRegistry.getMagnet().easingAccelWeight;
        const float magnetR2 = magnetR * magnetR;
        const float invMagnetR = 1.f / magnetR;
        const float magnetizedSpeed = std::max(maxSpeed * gDataRegistry.getMagnet().magnetizedSpeedMult,
                                               gDataRegistry.getMagnet().magnetizedSpeedMin);

        qGems.each([&](flecs::entity e, const TransformComponent& gt, VelocityComponent& vel) {
            float dx = px - gt.x;
            float dy = py - gt.y;
            float dist2 = dx * dx + dy * dy;

            bool isMagnetized = e.has<MagnetizedTag>();
            // If not magnetized, non-alive player or gems outside magnet field should stall.
            if (!isMagnetized && (!magnetOn || dist2 > magnetR2)) {
                vel.vx = 0.f;
                vel.vy = 0.f;
                return;
            }

            if (dist2 < kStallDistSq) {
                vel.vx = 0.f;
                vel.vy = 0.f;
                return;
            }

            float dist = sqrtf(dist2);
            float invDist = 1.f / dist;
            float nx = dx * invDist;
            float ny = dy * invDist;

            if (isMagnetized) {
                vel.vx = nx * magnetizedSpeed;
                vel.vy = ny * magnetizedSpeed;
            } else {
                // Ease in so gems move slowly near the edge and accelerate inward.
                float t = 1.f - dist * invMagnetR;
                float spd = maxSpeed * (kEasingMin + kEasingAccel * t * t);
                vel.vx = nx * spd;
                vel.vy = ny * spd;
            }
        });
    });
}

// Collect gems that overlap the player and trigger gem-pickup weapon effects.
void RegisterGemCollectionSystem(flecs::world& world) {
    flecs::query<const TransformComponent, const HitboxComponent, HPComponent, GameStats> qPlayer =
        world.query_builder<const TransformComponent, const HitboxComponent, HPComponent, GameStats>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, const GemData, const HitboxComponent> qGems =
        world.query_builder<const TransformComponent, const GemData, const HitboxComponent>()
            .with<GemTag>()
            .with<ActiveTag>()
            .build();

    world.system("GemCollectionSystem").kind(PhaseCombat).run([qPlayer, qGems](flecs::iter&) {
        float px = 0;
        float py = 0;
        float phbR = 10.f;
        bool playerAlive = false;
        float* pXP = nullptr;
        int* pGems = nullptr;

        qPlayer.each([&](const TransformComponent& pt, const HitboxComponent& phb, HPComponent& hp, GameStats& stats) {
            if (hp.current <= 0.f)
                return;
            px = pt.x;
            py = pt.y;
            phbR = phb.radius;
            pXP = &stats.xp;
            pGems = &stats.gemsCollected;
            playerAlive = true;
        });
        if (!playerAlive)
            return;

        const float playerRadius = gDataRegistry.getPlayer().gemCollectionRadius;
        int sfxEmittedCount = 0;
        int activePickupCues = CountAbsorbCues();
        int pickupCuesEmitted = 0;
        constexpr int kMaxActivePickupCues = 8;
        constexpr int kMaxPickupCuesPerTick = 3;

        qGems.each([&](flecs::entity e, const TransformComponent& gt, const GemData& gd, const HitboxComponent& ghb) {
            float dx = px - gt.x;
            float dy = py - gt.y;
            float r = playerRadius + ghb.radius;
            if (dx * dx + dy * dy > r * r)
                return;

            if (pXP)
                *pXP += gd.experience * gUpgradeBonuses.xpMult;
            if (pGems)
                (*pGems)++;

#ifdef _DEBUG
            std::cout << "[Gem] Collected T" << gd.tier << " (+xp " << gd.experience << ") total=" << (pXP ? *pXP : 0.f)
                      << '\n';
#endif

            if (sfxEmittedCount < 3) {
                EmitAudioEvent(SoundID::kGemPickup, 0.8f, px, py, 160);
                sfxEmittedCount++;
            }

            // A separate open glyph is attached to the actual collected
            // tier and position. Bound both concurrency and per-tick
            // emission so repeated collection cannot flood the field.
            if (activePickupCues < kMaxActivePickupCues && pickupCuesEmitted < kMaxPickupCuesPerTick) {
                const VfxCueLook tone = gd.tier == 2   ? VfxCueLook::AbsorbHeal
                                        : gd.tier >= 3 ? VfxCueLook::AbsorbGold
                                                       : VfxCueLook::AbsorbTeal;
                if (SpawnAbsorbCue(gt.x, gt.y, tone)) {
                    ++activePickupCues;
                    ++pickupCuesEmitted;
                }
            }

            gPoolManager.release(e, PoolType::Gem);
        });
    });
}

// Expire gems that were not picked up in time.
void RegisterGemLifetimeSystem(flecs::world& world) {
    flecs::query<GemData> qGems = world.query_builder<GemData>().with<GemTag>().with<ActiveTag>().build();

    world.system("GemLifetimeSystem").kind(PhaseCombat).run([qGems](flecs::iter& it) {
        float dt = IsTimeFrozen(it.world()) ? 0.f : it.delta_time(); // lifetimes wait
        qGems.each([dt](flecs::entity e, GemData& gd) {
            // A gem collected earlier this frame may still appear here because
            // ActiveTag removal is deferred. Skip anything already inactive.
            if (!e.has<ActiveTag>())
                return;
            gd.lifetime -= dt;
            if (gd.lifetime <= 0.f)
                gPoolManager.release(e, PoolType::Gem);
        });
    });
}
