#include "systems/upgrade_hud_system.hpp"
#include "core/ecs_world.hpp"
#include "core/game_runtime.hpp"
#include "data/data_registry.hpp"
#include "components/gameplay.hpp"
#include "components/boss_abilities.hpp"
#include "components/combat.hpp"
#include "components/upgrades.hpp"
#include "components/input.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/vfx.hpp"
#include "systems/audio_system.hpp"
#include "render/camera_state.hpp"
#include "systems/upgrade_bonuses.hpp"
#include <raylib.h>

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <random>

// RNG seeded from random_device so each session produces a different card sequence.
static std::mt19937 sUpgradeRng{std::random_device{}()};

// Global flag read by TickGameplayWorld to freeze the ECS world while the
// upgrade card HUD is open. Updated by openHUDBatch / closeHUD.
bool gUpgradeHUDIsActive = false;

// Helpers

// Draw 3 upgrade cards from the live pool.
// One-time upgrades already owned are excluded. Fisher-Yates partial shuffle.
static void populateUpgradeCards(UpgradeHUDState& state, const PlayerUpgrades& upgrades) {
    UpgradeID available[kUpgradeCount];
    int availCount = 0;
    for (int i = 0; i < kUpgradeCount; ++i) {
        if (CanAddUpgradeStack(static_cast<UpgradeID>(i), upgrades))
            available[availCount++] = static_cast<UpgradeID>(i);
    }

    int draw = std::min(availCount, 3);
    for (int i = 0; i < draw; ++i) {
        std::uniform_int_distribution<int> d(i, availCount - 1);
        int j = d(sUpgradeRng);
        std::swap(available[i], available[j]);
    }

    for (int i = 0; i < 3; ++i) {
        if (i < draw) {
            int idx = static_cast<int>(available[i]);
            const UpgradeDef& def = kUpgradeDefs[idx];
            state.cards[i].id = idx;
            state.cards[i].stackOwned = upgrades.stacks[idx];
            std::snprintf(state.cards[i].name, sizeof(state.cards[i].name), "%s", def.name);
            FormatUpgradeDesc(def.id, state.cards[i].desc, sizeof(state.cards[i].desc));
        } else {
            state.cards[i].id = -1;
            state.cards[i].stackOwned = 0;
            std::snprintf(state.cards[i].name, sizeof(state.cards[i].name), "%s", "---");
            std::snprintf(state.cards[i].desc, sizeof(state.cards[i].desc), "%s", "Pool exhausted.");
        }
    }
}

// Increment the chosen card only while another stack can change gameplay.
static bool applyUpgrade(PlayerUpgrades& upgrades, int cardId) {
    if (cardId < 0 || cardId >= kUpgradeCount)
        return false;
    const UpgradeID id = static_cast<UpgradeID>(cardId);
    if (!CanAddUpgradeStack(id, upgrades))
        return false;
    ++upgrades.stacks[cardId];
    RecomputeUpgradeBonuses(upgrades);
    std::cout << "[ContextualHUD] Applied: " << kUpgradeDefs[cardId].name
              << " (stack=" << static_cast<int>(upgrades.stacks[cardId]) << ")\n";
    return true;
}

static void openHUDBatch(UpgradeHUDState& state, const PlayerUpgrades& upgrades) {
    while (true) {
        populateUpgradeCards(state, upgrades);

        // Skip batch immediately if no upgrades are available (all slots id == -1)
        bool anyAvailable = (state.cards[0].id >= 0 || state.cards[1].id >= 0 || state.cards[2].id >= 0);
        if (anyAvailable)
            break;

        std::cout << "[ContextualHUD] Skipped batch — pool empty at step=" << state.upgradeStep << '\n';
        if (state.pendingBatches > 0) {
            --state.pendingBatches;
            // loop back to try next pending batch
        } else {
            return; // no batches left, nothing to open
        }
    }

    state.active = true;
    state.focusIdx = 0;
    state.timeoutTimer = 0.f;
    state.delayTimer = 0.f;
    gUpgradeHUDIsActive = true;
    std::cout << "[ContextualHUD] Opened - step=" << state.upgradeStep << " nextTH=" << state.nextThresholdXP << '\n';
}

static void closeHUD(UpgradeHUDState& state, const PlayerUpgrades& upgrades) {
    state.active = false;
    state.timeoutTimer = 0.f;
    if (state.pendingBatches > 0) {
        state.delayTimer = gDataRegistry.getPlayer().hudDelay;
    } else {
        state.delayTimer = 0.f;
    }
    gUpgradeHUDIsActive = false;
}

// Closing on a choice holds the world still a little longer: the cards covered the
// field, and the player needs a moment to find the ship again before time resumes.
static void closeHUDAfterChoice(UpgradeHUDState& state, const PlayerUpgrades& upgrades) {
    closeHUD(state, upgrades);
    gHitStop.trigger(gDataRegistry.getPlayer().hudResumeDelay);
}

// RegisterUpgradeThresholdSystem
// PhaseCombat: fires after GemCollectionSystem; checks cumulative XP vs TH(n)
void RegisterUpgradeThresholdSystem(flecs::world& world) {
    flecs::query<const GameStats, UpgradeHUDState, const PlayerUpgrades> q =
        world.query_builder<const GameStats, UpgradeHUDState, const PlayerUpgrades>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    world.system("UpgradeThresholdSystem").kind(PhaseCombat).run([q](flecs::iter& it) {
        q.each([&it](flecs::entity e, const GameStats& stats, UpgradeHUDState& state, const PlayerUpgrades& upgrades) {
            if (const HPComponent* hp = e.try_get<HPComponent>()) {
                if (hp->current <= 0.f)
                    return;
            }
            while (stats.xp >= state.nextThresholdXP) {
                ++state.upgradeStep;
                // calcUpgradeThreshold must advance nextThresholdXP by a
                // strictly positive amount; a <=0 result would never move the
                // threshold past xp and spin this loop forever. Clamp to a
                // small positive minimum as a defensive floor.
                const auto& pdC = gDataRegistry.getPlayer();
                float step = calcUpgradeThresholdPower(state.upgradeStep, pdC.levelXpBase, pdC.levelXpExponent);
                if (step <= 0.f)
                    step = 1.f;
                state.nextThresholdXP += step;
                std::cout << "[Threshold] Step " << state.upgradeStep
                          << " reached. Next at xp=" << state.nextThresholdXP << '\n';
                gPlayerBuffGlow.trigger(255, 215, 90);
                EmitAudioEvent(SoundID::kLevelUp, 1.f, gCameraState.camera.target.x, gCameraState.camera.target.y,
                               0); // triggers ducking
                // Level-up juice: brief screen shake (magnitude/duration from vfx_config).
                const auto& vfxCfg = gDataRegistry.getVFX();
                gScreenShake.trigger(vfxCfg.levelUpShakeMag, vfxCfg.levelUpShakeDur);

                ++state.pendingBatches;
                if (!state.active && state.delayTimer <= 0.f) {
                    state.delayTimer = pdC.hudDelay;
                }
            }
        });
    });
}

// RegisterContextualHUDSystem
// PhaseCombat: input handling + timeout; runs after UpgradeThresholdSystem
void RegisterContextualHUDSystem(flecs::world& world) {
    flecs::query<const InputComponent, UpgradeHUDState, PlayerUpgrades, GameStats, const TransformComponent,
                 const DashState>
        q = world
                .query_builder<const InputComponent, UpgradeHUDState, PlayerUpgrades, GameStats,
                               const TransformComponent, const DashState>()
                .with<PlayerTag>()
                .with<ActiveTag>()
                .build();

    // Danger queries for entities that suppress the HUD from opening.
    flecs::query<const TransformComponent, const BossAbilitySet> qBoss =
        world.query_builder<const TransformComponent, const BossAbilitySet>().with<BossTag>().with<ActiveTag>().build();
    flecs::query<const TransformComponent> qEnemy =
        world.query_builder<const TransformComponent>().with<EnemyTag>().with<ActiveTag>().build();
    flecs::query<const TransformComponent> qEnemyBullet =
        world.query_builder<const TransformComponent>().with<EnemyBulletTag>().with<ActiveTag>().build();

    world.system("ContextualHUDSystem").kind(PhaseCombat).run([q, qBoss, qEnemy, qEnemyBullet](flecs::iter& it) {
        const float simulationDt = std::min(it.delta_time(), kMaxFrameStepSeconds);
        const float frameDt = std::min(GetFrameTime(), kMaxFrameStepSeconds);

        q.each([simulationDt, frameDt, &qBoss, &qEnemy,
                &qEnemyBullet](flecs::entity player, const InputComponent& inp, UpgradeHUDState& state,
                               PlayerUpgrades& upgrades, GameStats& stats, const TransformComponent& pt,
                               const DashState& dash) {
            // No cards at 0 HP: the card UI is hidden there, and an open HUD keeps the world frozen
            // over the death sequence. A Revive has already restored HP in CombatSystem by now.
            if (const HPComponent* hp = player.try_get<HPComponent>(); hp && hp->current <= 0.f) {
                if (state.active)
                    closeHUD(state, upgrades);
                return;
            }
            // The world is intentionally time-scaled to zero while the
            // card HUD is open, but its own timeout must keep counting.
            const float dt = state.active && frameDt > 0.f ? frameDt : simulationDt;
            state.pickupSuppressTimer = std::max(0.f, state.pickupSuppressTimer - dt);

            if (!state.active) {
                if (state.pendingBatches > 0) {
                    // Suppress HUD opening while the player/boss is
                    // dashing, the player is invulnerable, a danger
                    // entity is nearby, or a pickup was just collected.
                    const float suppressR = gDataRegistry.getPlayer().hudSuppressRadius;
                    const float suppressR2 = suppressR * suppressR;

                    bool nearbyEnemy = false;
                    bool nearbyEnemyBullet = false;
                    bool bossDashing = false;

                    auto isNearby = [&](const TransformComponent& et) {
                        const float dx = pt.x - et.x;
                        const float dy = pt.y - et.y;
                        return dx * dx + dy * dy < suppressR2;
                    };
                    qEnemy.each([&](const TransformComponent& et) {
                        if (isNearby(et))
                            nearbyEnemy = true;
                    });
                    qEnemyBullet.each([&](const TransformComponent& et) {
                        if (isNearby(et))
                            nearbyEnemyBullet = true;
                    });
                    qBoss.each([&](const TransformComponent& et, const BossAbilitySet& abilities) {
                        if (abilities.isCharging)
                            bossDashing = true;
                    });

                    const bool suppressed =
                        ShouldSuppressUpgradeHUD(dash.isActive, dash.iframeActive, bossDashing, nearbyEnemy,
                                                 nearbyEnemyBullet, state.pickupSuppressTimer > 0.f);

                    if (!suppressed) {
                        state.delayTimer -= dt;
                        if (state.delayTimer <= 0.f) {
                            state.delayTimer = 0.f;
                            --state.pendingBatches;
                            openHUDBatch(state, upgrades);
                        }
                    }
                }
                return;
            }

            // Timeout auto-confirms the focused card instead of consuming
            // the earned upgrade batch. This follows the same apply/count/
            // audio path as an explicit player selection.
            state.timeoutTimer += dt;
            if (state.timeoutTimer >= gDataRegistry.getPlayer().hudTimeout) {
                const int timeoutSelection = ResolveUpgradeHUDTimeoutSelection(state);
                if (timeoutSelection >= 0 && applyUpgrade(upgrades, state.cards[timeoutSelection].id)) {
                    EmitAudioEvent(SoundID::kUiClick, 0.9f, gCameraState.camera.target.x, gCameraState.camera.target.y,
                                   100);
                    stats.upgradeCount++;
                    std::cout << "[ContextualHUD] Timeout - auto-selected card " << timeoutSelection << '\n';
                } else {
                    // openHUDBatch() normally guarantees at least one live
                    // card. Keep this defensive branch non-blocking if the
                    // state is externally corrupted or the pool changes.
                    std::cout << "[ContextualHUD] Timeout - no valid card\n";
                }
                closeHUDAfterChoice(state, upgrades);
                return;
            }

            // Direct select 1 / 2 / 3
            int selected = -1;
            if (state.clickedCardIdx >= 0 && state.clickedCardIdx < 3) {
                selected = state.clickedCardIdx;
                state.clickedCardIdx = -1;
            } else if (inp.selectCard1)
                selected = 0;
            else if (inp.selectCard2)
                selected = 1;
            else if (inp.selectCard3)
                selected = 2;

            if (selected >= 0) {
                // only count + close if a valid upgrade was applied;
                // an empty/invalid card (id<0) must not consume the pick.
                if (applyUpgrade(upgrades, state.cards[selected].id)) {
                    EmitAudioEvent(SoundID::kUiClick, 0.9f, gCameraState.camera.target.x, gCameraState.camera.target.y,
                                   100);
                    stats.upgradeCount++;
                    closeHUDAfterChoice(state, upgrades);
                }
                return;
            }

            // Tab: cycle focus 0 -> 1 -> 2 -> 0.
            if (inp.cycleFocus)
                state.focusIdx = (state.focusIdx + 1) % 3;

            // Enter: confirm focused card
            if (inp.confirmCard) {
                // same guard as direct-select above.
                if (applyUpgrade(upgrades, state.cards[state.focusIdx].id)) {
                    EmitAudioEvent(SoundID::kUiClick, 0.9f, gCameraState.camera.target.x, gCameraState.camera.target.y,
                                   100);
                    stats.upgradeCount++;
                    closeHUDAfterChoice(state, upgrades);
                }
                return;
            }

            // Skip the batch and pull the next threshold closer by 50%.
            if (inp.skipBatch) {
                const auto& pdS = gDataRegistry.getPlayer();
                // Refund for the step that was just triggered, pulling the next threshold closer
                float refund =
                    calcUpgradeThresholdPower(state.upgradeStep, pdS.levelXpBase, pdS.levelXpExponent) * 0.5f;
                state.nextThresholdXP -= refund;
                // never drop the threshold at/below current XP, or the
                // trigger loop (xp >= nextThresholdXP) re-fires immediately
                // causing a cascade of upgrade popups.
                if (state.nextThresholdXP <= stats.xp)
                    state.nextThresholdXP = stats.xp + 1.f;
                std::cout << "[ContextualHUD] Skip - refund=" << refund << " nextTH=" << state.nextThresholdXP << '\n';
                closeHUDAfterChoice(state, upgrades);
            }
        });
    });
}

void ResetUpgradeRNG(uint64_t seed) {
    if (seed == 0)
        sUpgradeRng.seed(std::random_device{}());
    else {
        std::seed_seq seedWords{
            static_cast<std::uint32_t>(seed),
            static_cast<std::uint32_t>(seed >> 32),
        };
        sUpgradeRng.seed(seedWords);
    }
}

void ResyncUpgradeHUDFlag(flecs::world& world) {
    bool active = false;
    world.query_builder<const UpgradeHUDState>().with<PlayerTag>().with<ActiveTag>().build().each(
        [&](const UpgradeHUDState& hud) { active = hud.active; });
    gUpgradeHUDIsActive = active;
}
