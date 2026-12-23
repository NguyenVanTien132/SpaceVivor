// tests/weapon_system_tests.cpp
// Unit tests for weapon give/merge mechanics and weapon rules.
// These test GiveWeaponByDef (merge logic) without needing a live ECS world.

#include "gtest/gtest.h"
#include "systems/weapon_rules.hpp"
#include "data/data_registry.hpp"
#include "components/gameplay.hpp"
#include "data/data_types.hpp"

#include <iostream>

// ---- Helper: build a minimal WeaponDef ----
static WeaponDef MakeWeapon(int id, int ultimateDefId) {
    WeaponDef d;
    d.id = id;
    d.ultimateDefId = ultimateDefId;
    d.name = "test_weapon_" + std::to_string(id);
    d.unlockCost = 0;
    return d;
}

// ---- Helper: make a weapon def with no ultimate ----
static WeaponDef MakeWeaponNoUlt(int id) {
    WeaponDef d;
    d.id = id;
    d.ultimateDefId = -1;
    d.name = "no_ult_" + std::to_string(id);
    return d;
}

// ============================================================
// GiveWeaponByDef — basic add
// ============================================================

TEST(WeaponRules, GiveFirstCopyAddsToSlot) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeapon(3, 23);
    bool merged = GiveWeaponByDef(pw, def);
    EXPECT_FALSE(merged) << "First copy should not trigger merge";
    EXPECT_EQ(pw.count, 1);
    EXPECT_EQ(pw.slots[0].defId, 3);
    EXPECT_FALSE(pw.slots[0].isUltimate);
}

TEST(WeaponRules, GiveSecondCopyAddsSeparateSlot) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeapon(3, 23);
    GiveWeaponByDef(pw, def);
    bool merged = GiveWeaponByDef(pw, def);
    EXPECT_FALSE(merged) << "Second copy should not trigger merge";
    EXPECT_EQ(pw.count, 2);
    EXPECT_EQ(pw.slots[0].defId, 3);
    EXPECT_EQ(pw.slots[1].defId, 3);
}

TEST(WeaponRules, ThirdCopyTriggersUltimateMerge) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeapon(3, 23);
    GiveWeaponByDef(pw, def);               // copy 1
    GiveWeaponByDef(pw, def);               // copy 2
    bool merged = GiveWeaponByDef(pw, def); // copy 3 → merge
    EXPECT_TRUE(merged) << "Third copy should trigger merge";
    // Should have exactly 1 slot: the ultimate
    EXPECT_EQ(pw.count, 1);
    EXPECT_EQ(pw.slots[0].defId, 23) << "Ultimate defId should be 23";
    EXPECT_TRUE(pw.slots[0].isUltimate);
    EXPECT_EQ(pw.slots[0].stackCount, 3);
    EXPECT_EQ(CountWeaponCards(pw), 3);
}

TEST(WeaponRules, MergeRemovesBothBaseCopies) {
    PlayerWeapons pw{};
    WeaponDef def3 = MakeWeapon(3, 23);
    WeaponDef def4 = MakeWeapon(4, 24);
    // Add weapon 4 first (should NOT be removed during weapon 3 merge)
    GiveWeaponByDef(pw, def4);
    GiveWeaponByDef(pw, def3);
    GiveWeaponByDef(pw, def3);
    GiveWeaponByDef(pw, def3); // merge
    // Result: def4 still there, def3 ultimate added
    EXPECT_EQ(pw.count, 2);
    bool hasUlt = false, hasDef4 = false;
    for (int i = 0; i < pw.count; ++i) {
        if (pw.slots[i].defId == 23 && pw.slots[i].isUltimate)
            hasUlt = true;
        if (pw.slots[i].defId == 4)
            hasDef4 = true;
    }
    EXPECT_TRUE(hasUlt) << "Ultimate slot should exist after merge";
    EXPECT_TRUE(hasDef4) << "Other weapon should be preserved";
}

TEST(WeaponRules, RemoveBaseReversesUltimateMerge) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeapon(3, 23);
    GiveWeaponByDef(pw, def);
    GiveWeaponByDef(pw, def);
    GiveWeaponByDef(pw, def);

    EXPECT_TRUE(RemoveWeaponByBaseDef(pw, def));
    ASSERT_EQ(pw.count, 2);
    EXPECT_EQ(CountWeaponCards(pw), 2);
    EXPECT_EQ(pw.slots[0].defId, def.id);
    EXPECT_EQ(pw.slots[1].defId, def.id);
    EXPECT_FALSE(pw.slots[0].isUltimate);
    EXPECT_FALSE(pw.slots[1].isUltimate);
}

TEST(WeaponRules, RemoveBaseRemovesOneRegularCopyBeforeUltimate) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeapon(3, 23);
    GiveWeaponByDef(pw, def);
    GiveWeaponByDef(pw, def);

    EXPECT_TRUE(RemoveWeaponByBaseDef(pw, def));
    ASSERT_EQ(pw.count, 1);
    EXPECT_EQ(pw.slots[0].defId, def.id);
    EXPECT_FALSE(pw.slots[0].isUltimate);
}

TEST(WeaponRules, RemoveBaseCannotReverseWhenWeaponSlotsAreFull) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeapon(3, 23);
    pw.count = kMaxWeaponSlots;
    for (int i = 0; i < pw.count; ++i)
        pw.slots[i] = {def.ultimateDefId, 0.f, 1, true};

    EXPECT_FALSE(RemoveWeaponByBaseDef(pw, def));
    EXPECT_EQ(pw.count, kMaxWeaponSlots);
}

TEST(WeaponRules, NoMergeWhenNoUltimate) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeaponNoUlt(5);
    GiveWeaponByDef(pw, def);
    GiveWeaponByDef(pw, def);
    bool merged = GiveWeaponByDef(pw, def); // no ult defined
    EXPECT_FALSE(merged) << "No merge should occur when ultimateDefId is -1";
    // All 3 copies should remain
    EXPECT_EQ(pw.count, 3);
}

TEST(WeaponRules, InvalidDefIdReturnsFalse) {
    PlayerWeapons pw{};
    WeaponDef bad;
    bad.id = -1;
    bad.ultimateDefId = -1;
    bool result = GiveWeaponByDef(pw, bad);
    EXPECT_FALSE(result);
    EXPECT_EQ(pw.count, 0) << "Invalid weapon should not be added";
}

TEST(WeaponRules, BossDropSelectionUsesConfiguredRarityWeights) {
    PlayerData player{};
    const std::vector<WeaponRarity> candidates{
        WeaponRarity::Common,
        WeaponRarity::Rare,
        WeaponRarity::Epic,
    };

    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(candidates, player, 0.50f), 0);
    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(candidates, player, 0.70f), 1);
    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(candidates, player, 0.90f), 2);
    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(candidates, player, 0.99f), 2);
}

TEST(WeaponRules, FamilyHeldAsSixCardsDropsAtHalfWeight) {
    const WeaponDef gun = MakeWeapon(3, 23);
    PlayerWeapons pw{};
    for (int i = 0; i < 5; ++i)
        GiveWeaponByDef(pw, gun); // one Ultimate (3 cards) plus two copies
    EXPECT_EQ(CountFamilyWeaponCards(pw, gun), 5);
    EXPECT_FLOAT_EQ(WeaponDropWeightScale(gun, pw), 1.f);
    GiveWeaponByDef(pw, gun);
    EXPECT_EQ(CountFamilyWeaponCards(pw, gun), 6);
    EXPECT_FLOAT_EQ(WeaponDropWeightScale(gun, pw), .5f);
    EXPECT_FLOAT_EQ(WeaponDropWeightScale(MakeWeapon(4, 24), pw), 1.f);

    // Two Common candidates, the first halved: weights 0.5 and 1, split at roll 1/3.
    PlayerData player{};
    const std::vector<WeaponRarity> commons{WeaponRarity::Common, WeaponRarity::Common};
    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(commons, player, 0.30f, {.5f, 1.f}), 0);
    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(commons, player, 0.36f, {.5f, 1.f}), 1);
    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(commons, player, 0.36f), 0);
}

TEST(WeaponRules, ZeroRarityWeightsFallBackToUniformSelection) {
    PlayerData player{};
    for (float& weight : player.weaponRarityWeights)
        weight = 0.f;
    const std::vector<WeaponRarity> candidates{
        WeaponRarity::Common,
        WeaponRarity::Rare,
        WeaponRarity::Epic,
    };

    EXPECT_EQ(SelectWeightedWeaponCandidateIndex(candidates, player, 0.60f), 1);
}

TEST(WeaponRules, SlotCapNotExceeded) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeaponNoUlt(7);
    // Fill up all slots
    for (int i = 0; i < kMaxWeaponSlots; ++i)
        GiveWeaponByDef(pw, def);
    EXPECT_EQ(pw.count, kMaxWeaponSlots);
    // Further copies become a compounded family damage bonus.
    GiveWeaponByDef(pw, def);
    EXPECT_EQ(pw.count, kMaxWeaponSlots) << "Count should not exceed kMaxWeaponSlots";
    EXPECT_EQ(pw.overflowDamageStacks[def.id], 1);
    EXPECT_FLOAT_EQ(WeaponFamilyDamageMultiplier(pw, def.id), 1.05f);
}

TEST(WeaponRules, FullInventoryPickupsCompoundFamilyDamage) {
    PlayerWeapons pw{};
    WeaponDef def = MakeWeaponNoUlt(7);
    for (int i = 0; i < kMaxWeaponSlots; ++i)
        GiveWeaponByDef(pw, def);

    GiveWeaponByDef(pw, def);
    GiveWeaponByDef(pw, def);

    EXPECT_EQ(pw.count, kMaxWeaponSlots);
    EXPECT_EQ(pw.overflowDamageStacks[def.id], 2);
    EXPECT_NEAR(WeaponFamilyDamageMultiplier(pw, def.id), 1.1025f, 0.00001f);
}

TEST(WeaponRules, UltimateResolvesToSameDamageFamilyAsBaseWeapon) {
    DataRegistry dr;
    dr.loadAll("data/");
    PlayerWeapons pw{};
    pw.overflowDamageStacks[0] = 3;

    const WeaponDef& ultimate = dr.getWeapon(20);
    EXPECT_EQ(WeaponFamilyBaseDefId(ultimate, dr.getAllWeapons()), 0);
    EXPECT_NEAR(WeaponFamilyDamageMultiplier(pw, 0), 1.05f * 1.05f * 1.05f, 0.00001f);
}

TEST(WeaponRules, PaidWeaponRequiresPersistentUnlockBeforeDrop) {
    WeaponDef paid = MakeWeapon(5, 25);
    paid.key = "ricochet_gun";
    paid.unlockCost = 500;

    EXPECT_FALSE(IsWeaponUnlockedForDrop(paid, {}));
    EXPECT_TRUE(IsWeaponUnlockedForDrop(paid, {"ricochet_gun"}));
}

TEST(WeaponRules, FreeWeaponIsAlwaysEligibleForDrop) {
    WeaponDef starter = MakeWeapon(0, 20);
    starter.key = "short_gun";
    starter.unlockCost = 0;

    EXPECT_TRUE(IsWeaponUnlockedForDrop(starter, {}));
}

TEST(WeaponRules, FullInventoryDoesNotOfferIneffectiveAbsentFamily) {
    DataRegistry dr;
    dr.loadAll("data/");
    PlayerWeapons owned{};
    owned.count = kMaxWeaponSlots;
    for (int i = 0; i < owned.count; ++i)
        owned.slots[i].defId = 20;
    EXPECT_TRUE(IsWeaponUsefulForDrop(dr.getWeapon(0), owned));
    EXPECT_FALSE(IsWeaponUsefulForDrop(dr.getWeapon(2), owned));
    owned.count--;
    EXPECT_TRUE(IsWeaponUsefulForDrop(dr.getWeapon(2), owned));
}

// ============================================================
// Data registry — weapon definitions load correctly
// ============================================================

TEST(WeaponData, AllBaseWeaponsHaveUltimateId) {
    DataRegistry dr;
    dr.loadAll("data/");
    const auto& weapons = dr.getAllWeapons();
    // Base weapons (id < 20) should have valid ultimateDefId
    for (const auto& w : weapons) {
        if (w.id >= 0 && w.id < 20) {
            EXPECT_GE(w.ultimateDefId, 20)
                << "Base weapon '" << w.name << "' (id=" << w.id << ") should have a valid ultimate def id";
        }
    }
}

TEST(WeaponData, WeaponCooldownsArePositive) {
    DataRegistry dr;
    dr.loadAll("data/");
    for (const auto& w : dr.getAllWeapons()) {
        EXPECT_GE(w.cooldown, 0.05f) << "Weapon '" << w.name << "' cooldown must be >= 0.05s (gameplay minimum)";
    }
}

TEST(WeaponData, WeaponDamageNonNegative) {
    DataRegistry dr;
    dr.loadAll("data/");
    for (const auto& w : dr.getAllWeapons()) {
        EXPECT_GE(w.damage, 0.f) << "Weapon '" << w.name << "' damage must be >= 0 (decoy can be 0)";
    }
}

TEST(WeaponData, WeaponBulletCountPositive) {
    DataRegistry dr;
    dr.loadAll("data/");
    for (const auto& w : dr.getAllWeapons()) {
        EXPECT_GT(w.bulletCount, 0) << "Weapon '" << w.name << "' bulletCount must be > 0";
    }
}

TEST(WeaponData, BossDropRarityWeightsLoadFromBalanceConfig) {
    DataRegistry dr;
    dr.loadAll("data/");
    const PlayerData& player = dr.getPlayer();

    EXPECT_FLOAT_EQ(player.weaponRarityWeights[0], 0.8f);
    EXPECT_FLOAT_EQ(player.weaponRarityWeights[1], 0.4f);
    EXPECT_FLOAT_EQ(player.weaponRarityWeights[2], 0.2f);
}

TEST(WeaponData, DecoyGunUsesEpicRarity) {
    DataRegistry dr;
    dr.loadAll("data/");

    const WeaponDef& decoy = dr.getWeapon(6);
    EXPECT_EQ(decoy.key, "decoy_gun");
    EXPECT_EQ(decoy.rarity, WeaponRarity::Epic);
}

TEST(WeaponData, BlackHoleGunIsAnEpicUnlockWithAStrongerUltimate) {
    DataRegistry dr;
    dr.loadAll("data/");

    const WeaponDef& gun = dr.getWeapon(7);
    EXPECT_EQ(gun.key, "blackhole_gun");
    EXPECT_EQ(gun.rarity, WeaponRarity::Epic);
    EXPECT_EQ(gun.unlockCost, 1500);
    EXPECT_EQ(gun.ultimateDefId, 27);
    // It aims along the densest line so the hole opens inside a crowd.
    EXPECT_EQ(gun.targeting, TargetingType::LineMax);
    ASSERT_EQ(gun.effects.size(), 1u);
    EXPECT_EQ(gun.effects[0].type, BulletEffectType::BlackHole);

    const WeaponDef& ultimate = dr.getWeapon(27);
    ASSERT_EQ(ultimate.effects.size(), 1u);
    EXPECT_EQ(ultimate.effects[0].type, BulletEffectType::BlackHole);
    EXPECT_GT(ultimate.effects[0].p1, gun.effects[0].p1); // bonus per object
    EXPECT_GT(ultimate.effects[0].p2, gun.effects[0].p2); // bonus cap
    EXPECT_GT(ultimate.effects[0].p3, gun.effects[0].p3); // larger hole
    EXPECT_LT(ultimate.cooldown, gun.cooldown);
}

TEST(WeaponData, DecoyExplosionsHitHalfAndFullMaxHp) {
    DataRegistry dr;
    dr.loadAll("data/");

    const WeaponDef& decoyUltimate = dr.getWeapon(26);
    ASSERT_EQ(decoyUltimate.effects.size(), 2u);
    EXPECT_EQ(decoyUltimate.effects[1].type, BulletEffectType::AOE);
    EXPECT_FLOAT_EQ(decoyUltimate.effects[1].p2, 1.0f); // 100% of max HP
    EXPECT_FLOAT_EQ(dr.getWeapon(6).effects[1].p2, 0.5f);
    EXPECT_FLOAT_EQ(decoyUltimate.effects[1].p3, 1.0f);
    EXPECT_FLOAT_EQ(WeaponBossDamagePerProjectileMult(decoyUltimate, dr.getBulletEffectDefaults().aoeDamageMult), 0.f);
}

TEST(WeaponData, BossDamageEstimatorIncludesOnHitAoe) {
    DataRegistry dr;
    dr.loadAll("data/");

    const WeaponDef& bomb = dr.getWeapon(3);
    const auto aoe = std::find_if(bomb.effects.begin(), bomb.effects.end(),
                                  [](const EffectDef& effect) { return effect.type == BulletEffectType::AOE; });
    ASSERT_NE(aoe, bomb.effects.end());
    EXPECT_FLOAT_EQ(WeaponBossDamagePerProjectileMult(bomb, dr.getBulletEffectDefaults().aoeDamageMult), 1.f + aoe->p2);
}
