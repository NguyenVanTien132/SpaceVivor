#pragma once

#include "flecs.h"
#include "components/gameplay.hpp"
#include "data/data_registry.hpp"
#include <algorithm>
#include <cstdint>

// Pure policy used by the runtime and tests. A card popup must not open while
// the player or boss is dashing, danger is nearby, or a pickup was just taken.
inline bool ShouldSuppressUpgradeHUD(bool playerDashing, bool playerInvulnerable, bool bossDashing, bool nearbyEnemy,
                                     bool nearbyEnemyBullet, bool recentPickup) {
    return playerDashing || playerInvulnerable || bossDashing || nearbyEnemy || nearbyEnemyBullet || recentPickup;
}

// Resolve the card that should be auto-selected when the HUD times out.
// The focused slot is authoritative whenever it contains a live card. The
// fallback only protects against defensive/edge states where focus points at a
// "Pool exhausted" slot; an earned upgrade batch must never be silently lost.
inline int ResolveUpgradeHUDTimeoutSelection(const UpgradeHUDState& state) {
    const int focused = std::clamp(state.focusIdx, 0, 2);
    if (state.cards[focused].id >= 0)
        return focused;
    for (int i = 0; i < 3; ++i) {
        if (state.cards[i].id >= 0)
            return i;
    }
    return -1;
}

inline void SuppressUpgradeHUDAfterPickup(flecs::entity player) {
    if (auto* hud = const_cast<UpgradeHUDState*>(player.try_get<UpgradeHUDState>())) {
        hud->pickupSuppressTimer =
            std::max(hud->pickupSuppressTimer, gDataRegistry.getPlayer().hudPickupSuppressDuration);
    }
}

// Opens the upgrade HUD when XP crosses the next threshold.
// Handles upgrade-card input, skip, and timeout flow.
void RegisterUpgradeThresholdSystem(flecs::world& world);
void RegisterContextualHUDSystem(flecs::world& world);
void ResetUpgradeRNG(uint64_t seed = 0);
// Re-synchronise gUpgradeHUDIsActive from the ECS UpgradeHUDState.
// Call this whenever the game resumes from Paused so that an upgrade card
// selection that was interrupted by a pause still freezes the world correctly.
void ResyncUpgradeHUDFlag(flecs::world& world);

// True while the upgrade-card HUD is open; read by TickGameplayWorld to freeze
// the ECS world so enemies don't attack during card selection.
extern bool gUpgradeHUDIsActive;
