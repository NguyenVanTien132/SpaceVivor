#pragma once

#include "flecs.h"
#include "components/tags.hpp"
#include "components/combat.hpp"
#include "components/physics.hpp"
#include "components/rendering.hpp"
#include "components/gameplay.hpp"
#include "data/data_registry.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

// Ship IDs intentionally match their starter weapon IDs where possible. The
// Lancer keeps ID 2 and the Demolisher ID 3 so ship selection does not change
// any existing weapon definition or ultimate-merge behavior.
enum class PlayerShipId : std::uint8_t {
    Vanguard = 0,
    Lancer = 2,
    Demolisher = 3,
};

// Which bullet chance a ship raises while it is flown. The chance values live in
// data/upgrades.json so they stay tunable next to the cards that share them.
enum class ShipPassiveKind : std::uint8_t {
    ExtraBullet, // Vanguard: volleys sometimes fire an extra bullet
    Pierce,      // Lancer: bullets sometimes pierce one more target
    Blast,       // Demolisher: hits sometimes detonate a small blast
};

struct PlayerShipDefinition {
    PlayerShipId id;
    int starterWeaponDefId;
    const char* name;
    const char* abilityName;
    const char* abilityDescription;
    float abilityCooldown; // fallback; Overclock reads active_abilities.json
    // Small ship accent tint; player stats stay at the existing baseline.
    std::uint8_t tintR;
    std::uint8_t tintG;
    std::uint8_t tintB;
    ShipPassiveKind passiveKind;
    const char* passiveName;

    // Asymmetric Archetype Base Stats
    float baseHp = 300.f;
    float baseSpeed = 360.f;
    float hitboxRadius = 15.6f;
    float dashSpeed = 660.f;
    float dashCooldown = 6.0f;
    float dashDuration = 0.6f;
    float iframeDuration = 0.7f;
};

inline constexpr std::array<PlayerShipDefinition, 3> kPlayerShipDefinitions{{
    {PlayerShipId::Vanguard, 0, "Vanguard", "Overclock", "Weapons cool down much faster for a few seconds.", 16.f, 35,
     205, 255, ShipPassiveKind::ExtraBullet, "Twin Volley",
     300.f, 360.f, 15.6f, 660.f, 6.0f, 0.6f, 0.7f},
    {PlayerShipId::Lancer, 2, "Lancer", "Time Freeze", "Freeze everything except you and your shots for a few seconds.",
     20.f, 155, 125, 255, ShipPassiveKind::Pierce, "Piercing Rounds",
     240.f, 405.f, 13.5f, 660.f, 4.8f, 0.6f, 0.75f},
    {PlayerShipId::Demolisher, 3, "Demolisher", "Suppression",
     "Enemies lose their special skills and only chase for a few seconds.", 22.f, 255, 160, 70, ShipPassiveKind::Blast,
     "Blast Rounds",
     380.f, 315.f, 18.0f, 720.f, 7.0f, 0.6f, 0.7f},
}};

struct PlayerShipSelection {
    PlayerShipId id = PlayerShipId::Vanguard;
};

struct PlayerAbilityState {
    float cooldownRemaining = 0.f;
    // Timed abilities: cooldownRemaining stays 0 while activeRemaining counts
    // down, then cooldownAfterActive becomes the cooldown (starts after the effect).
    float activeRemaining = 0.f;
    float activeDuration = 0.f;
    float cooldownAfterActive = 0.f;
};

inline void AdvancePlayerAbilityCooldown(PlayerAbilityState& state, float dt) {
    if (dt <= 0.f)
        return;
    state.cooldownRemaining = std::max(0.f, state.cooldownRemaining - dt);
}

inline bool CanActivatePlayerAbility(const PlayerAbilityState& state, bool playerAlive, bool abilityPressed,
                                     float simulationDt) {
    return playerAlive && abilityPressed && simulationDt > 0.f && state.cooldownRemaining <= 0.f &&
           state.activeRemaining <= 0.f;
}

inline void StartPlayerAbilityCooldown(PlayerAbilityState& state, float duration) {
    state.cooldownRemaining = std::max(0.f, duration);
}

inline void StartPlayerAbilityEffect(PlayerAbilityState& state, float duration, float cooldownAfter) {
    state.activeRemaining = state.activeDuration = std::max(0.f, duration);
    state.cooldownAfterActive = std::max(0.f, cooldownAfter);
}

inline void TickPlayerAbilityActive(PlayerAbilityState& state, float dt) {
    if (dt <= 0.f || state.activeRemaining <= 0.f)
        return;
    state.activeRemaining = std::max(0.f, state.activeRemaining - dt);
    if (state.activeRemaining <= 0.f)
        state.cooldownRemaining = state.cooldownAfterActive;
}

inline PlayerShipDefinition GetPlayerShipDefinition(PlayerShipId id) {
    PlayerShipDefinition def = kPlayerShipDefinitions.front();
    for (const PlayerShipDefinition& definition : kPlayerShipDefinitions) {
        if (definition.id == id) {
            def = definition;
            break;
        }
    }
    if (gDataRegistry.isLoaded() && gDataRegistry.getPlayer().hp > 0.f) {
        const auto& pd = gDataRegistry.getPlayer();
        if (def.id == PlayerShipId::Vanguard) {
            def.baseHp = pd.hp;
            def.baseSpeed = pd.speed;
            def.hitboxRadius = pd.hitboxRadius;
            def.dashSpeed = pd.dashSpeed;
            def.dashCooldown = pd.dashCooldown;
            def.dashDuration = pd.dashDuration;
            def.iframeDuration = pd.iframeDuration;
        } else if (def.id == PlayerShipId::Lancer) {
            def.baseHp = pd.hp * (240.f / 300.f);
            def.baseSpeed = pd.speed * (405.f / 360.f);
            def.hitboxRadius = pd.hitboxRadius * (13.5f / 15.6f);
            def.dashSpeed = pd.dashSpeed;
            def.dashCooldown = pd.dashCooldown * (4.8f / 6.0f);
            def.dashDuration = pd.dashDuration;
            def.iframeDuration = pd.iframeDuration * (0.75f / 0.7f);
        } else if (def.id == PlayerShipId::Demolisher) {
            def.baseHp = pd.hp * (380.f / 300.f);
            def.baseSpeed = pd.speed * (315.f / 360.f);
            def.hitboxRadius = pd.hitboxRadius * (18.0f / 15.6f);
            def.dashSpeed = pd.dashSpeed * (720.f / 660.f);
            def.dashCooldown = pd.dashCooldown * (7.0f / 6.0f);
            def.dashDuration = pd.dashDuration;
            def.iframeDuration = pd.iframeDuration;
        }
    }
    return def;
}

inline PlayerShipId NormalizePlayerShipId(PlayerShipId id) {
    return GetPlayerShipDefinition(id).id;
}

// The chosen ship lives on the player entity so it survives menu transitions,
// run resets, and result-screen restarts with the same Flecs world.
inline PlayerShipId GetSelectedPlayerShip(flecs::world& world) {
    PlayerShipId selected = PlayerShipId::Vanguard;
    world.query_builder<const PlayerShipSelection>().with<PlayerTag>().build().each(
        [&](const PlayerShipSelection& selection) { selected = NormalizePlayerShipId(selection.id); });
    return selected;
}

inline void SetSelectedPlayerShip(flecs::world& world, PlayerShipId id) {
    const PlayerShipId normalized = NormalizePlayerShipId(id);
    const PlayerShipDefinition& def = GetPlayerShipDefinition(normalized);
    world.query_builder<>().with<PlayerTag>().build().each([&](flecs::entity player) {
        player.set<PlayerShipSelection>({normalized});
        if (auto* hit = player.try_get_mut<HitboxComponent>())
            hit->radius = def.hitboxRadius;
        if (auto* dash = player.try_get_mut<DashState>()) {
            dash->dashSpeed = def.dashSpeed;
            dash->dashCooldown = def.dashCooldown;
            dash->dashDuration = def.dashDuration;
            dash->iframeDuration = def.iframeDuration;
        }
        if (auto* rend = player.try_get_mut<RenderComponent>()) {
            rend->r = def.tintR;
            rend->g = def.tintG;
            rend->b = def.tintB;
        }
        if (auto* hp = player.try_get_mut<HPComponent>()) {
            const float prevMax = hp->max > 0.f ? hp->max : def.baseHp;
            const float ratio = prevMax > 0.f ? std::clamp(hp->current / prevMax, 0.f, 1.f) : 1.f;
            hp->max = def.baseHp;
            hp->current = def.baseHp * ratio;
        }
        if (auto* stats = player.try_get_mut<PlayerStats>()) {
            stats->speed = def.baseSpeed;
        }
    });
}
