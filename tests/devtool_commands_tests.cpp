#include "systems/devtool_commands.hpp"

#include <gtest/gtest.h>

TEST(DevToolCommands, ResolvesEveryContext) {
    EXPECT_EQ(ResolveDevContext(GameState::MainMenu, false, false), DevContext::Menu);
    EXPECT_EQ(ResolveDevContext(GameState::InGame, false, false), DevContext::InGame);
    EXPECT_EQ(ResolveDevContext(GameState::Paused, false, false), DevContext::Paused);
    EXPECT_EQ(ResolveDevContext(GameState::InGame, true, false), DevContext::UpgradeCard);
    EXPECT_EQ(ResolveDevContext(GameState::InGame, false, true), DevContext::Dying);
    EXPECT_EQ(ResolveDevContext(GameState::InGame, true, true), DevContext::Dying);
    EXPECT_EQ(ResolveDevContext(GameState::ResultScreen, false, true), DevContext::Result);
}

TEST(DevToolCommands, CommandTableMatchesDesign) {
    const DevContext all[] = {DevContext::Menu,        DevContext::InGame, DevContext::Paused,
                              DevContext::UpgradeCard, DevContext::Dying,  DevContext::Result};
    for (DevContext context : all) {
        const bool playing = context == DevContext::InGame || context == DevContext::Paused;
        const bool outsideRun = context == DevContext::Menu || context == DevContext::Result;
        EXPECT_EQ(DevCommandAllowed(DevCommand::Spawn, context), playing);
        EXPECT_EQ(DevCommandAllowed(DevCommand::EditLoadout, context), playing);
        EXPECT_EQ(DevCommandAllowed(DevCommand::ReloadProgression, context), outsideRun);
    }
}

namespace {
WeaponDef DevWeapon(int id, int ultimateId) {
    WeaponDef def;
    def.id = id;
    def.ultimateDefId = ultimateId;
    return def;
}

PlayerWeapons FullInventory(int fillerId) {
    PlayerWeapons weapons;
    while (weapons.count < kMaxWeaponSlots)
        weapons.slots[weapons.count++] = {fillerId, 0.f, 1, false};
    return weapons;
}
} // namespace

TEST(DevToolCommands, AddOnFullInventoryGrantsNoOverflowStack) {
    PlayerWeapons weapons = FullInventory(1);
    EXPECT_FALSE(DevAddWeapon(weapons, DevWeapon(0, 20)));
    EXPECT_EQ(weapons.count, kMaxWeaponSlots);
    EXPECT_EQ(weapons.overflowDamageStacks[0], 0);
}

TEST(DevToolCommands, AddBelowCapacityUsesTheGameplayPath) {
    PlayerWeapons weapons;
    EXPECT_TRUE(DevAddWeapon(weapons, DevWeapon(0, 20)));
    EXPECT_EQ(weapons.count, 1);
    EXPECT_EQ(weapons.slots[0].defId, 0);
}

TEST(DevToolCommands, RemoveOnFullInventoryTurnsUltimateIntoOneCopy) {
    PlayerWeapons weapons = FullInventory(1);
    weapons.slots[5] = {20, 0.f, 3, true};
    EXPECT_TRUE(DevRemoveWeapon(weapons, DevWeapon(0, 20)));
    EXPECT_EQ(weapons.count, kMaxWeaponSlots);
    EXPECT_EQ(weapons.slots[5].defId, 0);
    EXPECT_FALSE(weapons.slots[5].isUltimate);
}

TEST(DevToolCommands, RemoveMissingWeaponChangesNothing) {
    PlayerWeapons weapons = FullInventory(1);
    EXPECT_FALSE(DevRemoveWeapon(weapons, DevWeapon(0, 20)));
    EXPECT_EQ(weapons.count, kMaxWeaponSlots);
}
