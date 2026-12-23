#include "systems/vfx_system.hpp"
#include "systems/vfx_cue.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "render/camera_state.hpp"
#include "components/transform.hpp"
#include "components/vfx.hpp"
#include "components/tags.hpp"

#include <algorithm>
#include <chrono> // wall-clock seed for per-run VFX RNG
#include <cmath>

// Global VFX state.
HitStopState gHitStop{};
ScreenShakeState gScreenShake{};
PlayerHitFlashState gPlayerHitFlash{};
PlayerBuffGlowState gPlayerBuffGlow{};
BossIncomingState gBossIncoming{};

// RNG for shake offsets and damage-text drift. Seeded from the wall clock in
// ResetVFXSystemState so runs differ.
static uint64_t s_vfxRng = 0xF00DCAFE12345678ULL;

static int s_suppressedDamageTexts = 0;

int SuppressedDamageTextCount() {
    return s_suppressedDamageTexts;
}

void ResetVFXSystemState() {
    const uint64_t seed = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    s_vfxRng = seed ? seed : 0xF00DCAFE12345678ULL; // guard against zero seed
    s_suppressedDamageTexts = 0;
    ClearVfxCues();
    gHitStop = {};
    gScreenShake = {};
    gPlayerHitFlash = {};
    gPlayerBuffGlow = {};
    gBossIncoming = {};
}
static uint64_t vxshift(uint64_t& s) {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
}
static float vrndF(uint64_t& s) {
    return static_cast<float>(vxshift(s) & 0x00FFFFFF) / 16777216.f;
}
static float vrndSym(uint64_t& s) {
    return vrndF(s) * 2.f - 1.f;
}

void SpawnDamageText(float x, float y, float amount, uint8_t r, uint8_t g, uint8_t b, bool crit) {
    const VFXConfigData& vfx = gDataRegistry.getVFX();
    const bool playerHit = r == vfx.playerDmgTextR && g == vfx.playerDmgTextG && b == vfx.playerDmgTextB;
    if (!HasDamageTextBudget(gPoolManager.available(PoolType::DamageText), crit, playerHit)) {
        ++s_suppressedDamageTexts;
        return;
    }
    auto text = gPoolManager.acquire(PoolType::DamageText);
    if (!text.is_valid())
        return;

    // Crits override color/scale from config so the flag is the single source of
    // truth; callers just pass crit=true rather than duplicating the gold color.
    // Small random velocity upward and slightly sideways
    float vx = vrndSym(s_vfxRng) * vfx.damageTextVelocityXRange;
    float vy = vfx.damageTextVelocityYBase - vrndF(s_vfxRng) * vfx.damageTextVelocityYVariance;
    float peakScale = 1.0f;
    if (crit) {
        r = vfx.critTextR;
        g = vfx.critTextG;
        b = vfx.critTextB;
        peakScale = vfx.damageTextCritScale;
    }

    text.add<ActiveTag>().add<DamageTextTag>().set<TransformComponent>({x, y}).set<DamageTextData>(
        {amount, vx, vy, vfx.damageTextLifetime, vfx.damageTextLifetime, r, g, b, peakScale, crit});
}

void RegisterVFXSystem(flecs::world& world) {
    // Decay FlashComponent timers after combat has had a chance to add them.
    flecs::query<FlashComponent> qFlash = world.query_builder<FlashComponent>().with<ActiveTag>().build();

    world.system("VFXFlashSystem").kind(PhaseCombat).run([qFlash](flecs::iter& it) {
        float dt = it.delta_time();
        qFlash.each([dt](flecs::entity, FlashComponent& flash) {
            if (flash.timer > 0.f) {
                flash.timer -= dt;
                if (flash.timer < 0.f)
                    flash.timer = 0.f;
            }
        });
    });

    // Age the sprite cues and drop the expired ones. Registered after every system that spawns a cue.
    world.system("VfxCueSystem").kind(PhaseCombat).run([](flecs::iter& it) { TickVfxCues(it.delta_time()); });

    // Move damage texts and fade them out
    flecs::query<TransformComponent, DamageTextData> qDamageTexts =
        world.query_builder<TransformComponent, DamageTextData>().with<ActiveTag>().with<DamageTextTag>().build();

    world.system("VFXDamageTextSystem").kind(PhaseCombat).run([qDamageTexts](flecs::iter& it) {
        float dt = it.delta_time();
        qDamageTexts.each([dt](flecs::entity e, TransformComponent& pos, DamageTextData& dtd) {
            pos.x += dtd.vx * dt;
            pos.y += dtd.vy * dt;

            dtd.lifetime -= dt;
            if (dtd.lifetime <= 0.f) {
                gPoolManager.release(e, PoolType::DamageText);
            }
        });
    });

    // Advance overlay timers once per simulation step.
    world.system("VFXOverlayTimerSystem").kind(PhaseCombat).run([](flecs::iter& it) {
        float dt = it.delta_time();

        gPlayerBuffGlow.timer = std::max(0.f, gPlayerBuffGlow.timer - dt);

        if (gPlayerHitFlash.timer > 0.f) {
            gPlayerHitFlash.timer -= dt;
            if (gPlayerHitFlash.timer < 0.f)
                gPlayerHitFlash.timer = 0.f;
        }

        if (gBossIncoming.active) {
            gBossIncoming.timer -= dt;
            if (gBossIncoming.timer <= 0.f)
                gBossIncoming.dismiss();
        }
    });

    // Camera shake. Registered before CameraSystem in the same phase; the order between the two
    // does not matter: this system writes camera.offset and the follow writes camera.target.
    world.system("VFXScreenShakeSystem").kind(PhaseCameraUpdate).run([](flecs::iter& it) {
        float dt = it.delta_time();
        float bw2 = gCameraState.baseWidth * 0.5f;
        float bh2 = gCameraState.baseHeight * 0.5f;

        if (gScreenShake.timer > 0.f) {
            gScreenShake.timer -= dt;
            if (gScreenShake.timer <= 0.f) {
                gScreenShake.timer = 0.f;
                gScreenShake.amplitude = 0.f;
                gCameraState.camera.offset = {bw2, bh2};
            } else {
                // Ease-out decay: amplitude falls with (timer/duration)^2 so
                // the impact hits hard on frame one and settles quickly,
                // instead of a flat full-amplitude rattle until cutoff.
                float k = (gScreenShake.duration > 0.f) ? gScreenShake.timer / gScreenShake.duration : 1.f;
                float decay = k * k;
                float amp = gScreenShake.amplitude * decay;
                // Whole texels only (amp is in world units), so the pixel grid never shimmers.
                const float z = gCameraState.camera.zoom;
                float ox = std::round(vrndSym(s_vfxRng) * amp * z);
                float oy = std::round(vrndSym(s_vfxRng) * amp * z);
                gCameraState.camera.offset = {bw2 + ox, bh2 + oy};
            }
        } else {
            gCameraState.camera.offset = {bw2, bh2};
        }
    });
}
