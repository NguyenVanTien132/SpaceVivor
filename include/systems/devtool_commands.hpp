#pragma once

#include "systems/weapon_rules.hpp"
#include "ui/game_state.hpp"

// Dev-tool rules kept free of ImGui and the ECS so tests can run them without a window.
enum class DevContext { Menu, InGame, Paused, UpgradeCard, Dying, Result };
enum class DevCommand { ReloadProgression, Spawn, EditLoadout };

constexpr DevContext ResolveDevContext(GameState state, bool upgradeHud, bool deathTriggered) {
    switch (state) {
    case GameState::InGame:
        return deathTriggered ? DevContext::Dying : upgradeHud ? DevContext::UpgradeCard : DevContext::InGame;
    case GameState::Paused:
        return DevContext::Paused;
    case GameState::ResultScreen:
        return DevContext::Result;
    default:
        return DevContext::Menu;
    }
}

constexpr bool DevCommandAllowed(DevCommand command, DevContext context) {
    if (command == DevCommand::ReloadProgression)
        return context == DevContext::Menu || context == DevContext::Result;
    return context == DevContext::InGame || context == DevContext::Paused;
}

// A full inventory turns GiveWeaponByDef into a hidden overflow damage stack.
inline bool DevAddWeapon(PlayerWeapons& weapons, const WeaponDef& def) {
    if (weapons.count >= kMaxWeaponSlots)
        return false;
    GiveWeaponByDef(weapons, def);
    return true;
}

// A full inventory has no room to split an ultimate into two copies, so it becomes one.
inline bool DevRemoveWeapon(PlayerWeapons& weapons, const WeaponDef& baseDef) {
    if (RemoveWeaponByBaseDef(weapons, baseDef))
        return true;
    if (weapons.count < kMaxWeaponSlots)
        return false;
    for (int i = 0; i < weapons.count; ++i) {
        if (weapons.slots[i].isUltimate && weapons.slots[i].defId == baseDef.ultimateDefId) {
            weapons.slots[i] = {baseDef.id, 0.f, 1, false};
            return true;
        }
    }
    return false;
}
