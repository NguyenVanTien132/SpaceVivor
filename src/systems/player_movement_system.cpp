#include "systems/audio_system.hpp"
#include "systems/player_movement_system.hpp"
#include "core/ecs_world.hpp"
#include "components/combat.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/gameplay.hpp"
#include "components/input.hpp"
#include "components/tags.hpp"
#include "data/data_registry.hpp"
#include "systems/hazard_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include <algorithm>
#include <cmath>

void RegisterPlayerMovementSystem(flecs::world& world) {
    // Update player velocity first in PhaseMovement so MovementSystem can
    // integrate the final velocity into position.
    // Build query once; drive from .run() so dt is fetched once per frame, not per entity.
    flecs::query<VelocityComponent, PlayerStats, DashState, const InputComponent, GameStats> q =
        world.query_builder<VelocityComponent, PlayerStats, DashState, const InputComponent, GameStats>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    world.system("PlayerMovementSystem").kind(PhaseMovement).run([q](flecs::iter& it) {
        float dt = it.delta_time();
        q.each([dt](flecs::entity e, VelocityComponent& vel, PlayerStats& stats, DashState& dash,
                    const InputComponent& inp, GameStats& gstats) {
            // A dead ship no longer accepts control or dash momentum, but keeps
            // drifting while exponential drag brings its existing velocity down.
            if (const HPComponent* hpc = e.try_get<HPComponent>()) {
                if (hpc->current <= 0.f) {
                    dash.isActive = false;
                    dash.dashTimer = 0.f;
                    const float dragF = std::exp(-stats.drag * dt);
                    vel.vx *= dragF;
                    vel.vy *= dragF;
                    return;
                }
            }

            // Timers.
            if (dash.cooldownTimer > 0.f)
                dash.cooldownTimer -= dt * CooldownTickScale(e);
            if (dash.dashTimer > 0.f) {
                dash.dashTimer -= dt;
                if (dash.dashTimer <= 0.f) {
                    dash.dashTimer = 0.f;
                    dash.isActive = false;
                    // Velocity carries over as momentum after the dash ends.
                }
            }
            if (dash.debuffGraceTimer > 0.f)
                dash.debuffGraceTimer = std::max(0.f, dash.debuffGraceTimer - dt);
            if (dash.iframeTimer > 0.f) {
                dash.iframeTimer -= dt;
                dash.iframeActive = (dash.iframeTimer > 0.f);
            }

            const float inputX = inp.moveX;
            const float inputY = inp.moveY;

            // Fire buffered dash input as soon as cooldown clears. Not on a frozen step (hit-stop):
            // the buffer timer does not run down there, so the dash starts when time resumes.
            bool canDash = dt > 0.f && (dash.cooldownTimer <= 0.f) && !dash.isActive && !dash.disabled;
            if (canDash && inp.dashBufferTimer > 0.f) {
                // Dash direction: current input first, then last stored direction.
                float dx = inputX, dy = inputY;
                float len = std::sqrt(dx * dx + dy * dy);
                const float kInputDead = gDataRegistry.getPlayer().inputDeadzoneThreshold;
                if (len > kInputDead) {
                    dx /= len;
                    dy /= len;
                } else {
                    dx = dash.lastDirX;
                    dy = dash.lastDirY;
                }

                vel.vx = dx * dash.dashSpeed;
                vel.vy = dy * dash.dashSpeed;

                dash.dashTimer = dash.dashDuration * gUpgradeBonuses.dashDurationMult;
                dash.iframeTimer = dash.iframeDuration; // not scaled by dashDurationMult
                dash.cooldownTimer = dash.dashCooldown * gUpgradeBonuses.dashCDRMult;
                // DashCooldown snapshotted at dash-start; picking DashCDR mid-dash doesn't
                // shorten the cooldown for that dash (intentional — avoids live-recompute complexity).
                dash.isActive = true;
                dash.iframeActive = true;
                dash.debuffGraceTimer = dash.iframeDuration + dash.debuffGraceSeconds;
                ClearDebuffs(e);
                gstats.dashCount++;

                // Dash whoosh at the player's position. Priority 90 keeps it
                // below combat SFX but above ambient chatter; > pitch threshold
                // (64) so repeated dashes get slight pitch variation.
                float px = 0.f, py = 0.f;
                if (const TransformComponent* tc = e.try_get<TransformComponent>()) {
                    px = tc->x;
                    py = tc->y;
                }
                EmitAudioEvent(SoundID::kDash, 1.f, px, py, 50);
            }

            // Normal movement uses thrust plus inertial drift.
            if (dash.isActive) {
                // Apply auxiliary thrust during dash and steer with current input.
                float dx = inputX, dy = inputY;
                float len = std::sqrt(dx * dx + dy * dy);
                const float kDashDead = gDataRegistry.getPlayer().dashSteerDeadzoneThreshold;
                if (len > kDashDead) {
                    dx /= len;
                    dy /= len;
                } else {
                    dx = dash.lastDirX;
                    dy = dash.lastDirY;
                }

                // dashAccel is deliberately high (speed * acceleration); velocity cap (dashSpeed) is the real limiter.
                float dashAccel = dash.dashSpeed * stats.acceleration;
                vel.vx += dx * dashAccel * dt;
                vel.vy += dy * dashAccel * dt;

                // Cap accumulated dash speed.
                float sp = std::sqrt(vel.vx * vel.vx + vel.vy * vel.vy);
                if (sp > dash.dashSpeed) {
                    float s = dash.dashSpeed / sp;
                    vel.vx *= s;
                    vel.vy *= s;
                }
            } else if (inputX != 0.f || inputY != 0.f) {
                // Held input ramps smoothly toward max speed.
                float targetVx = inputX * stats.speed;
                float targetVy = inputY * stats.speed;

                float t = 1.f - std::exp(-stats.acceleration * dt);
                vel.vx += (targetVx - vel.vx) * t;
                vel.vy += (targetVy - vel.vy) * t;
            } else {
                // Released input keeps inertial drift with gentle drag.
                float dragF = std::exp(-stats.drag * dt);
                vel.vx *= dragF;
                vel.vy *= dragF;
            }

            // Track the last non-zero direction for zero-input dashes.
            if (inputX != 0.f || inputY != 0.f) {
                float len = std::sqrt(inputX * inputX + inputY * inputY);
                dash.lastDirX = inputX / len;
                dash.lastDirY = inputY / len;
            }
        });
    });
}
