#include "gtest/gtest.h"

#include "components/meta_progression_codec.hpp"
#include "data/data_registry.hpp"
#include "progression/local_cache.hpp"
#include "progression/progression_json.hpp"
#include "progression/progression_manager.hpp"
#include "progression/progression_service.hpp"
#include "progression/tech_tree.hpp"
#include "components/player_ship.hpp"
#include "components/combat.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"

#include <nlohmann/json.hpp>
#include <limits>

namespace {
void ResetCacheWithEC(int ec) {
    gLocalCache.meta = nlohmann::json::object();
    EnsureProgressionMetaShape(gLocalCache.meta);
    gLocalCache.meta["ec"] = ec;
}
} // namespace

class ProgressionTest : public ::testing::Test {
protected:
    std::string originalPath_;

    void SetUp() override {
        gDataRegistry.loadAll("data/");
        originalPath_ = gLocalCache.getPath();
        gLocalCache.setPath("save/profile_test.json");
        ResetCacheWithEC(1000);
    }

    void TearDown() override {
        gLocalCache.clear();
        gLocalCache.setPath(originalPath_);
    }
};

TEST_F(ProgressionTest, UnlockFreeWeaponSucceeds) {
    const WeaponUnlockResult result = gProgression.unlockWeapon("short_gun");
    EXPECT_TRUE(result.ok) << ProgressionErrorMessage(result.error);
    EXPECT_EQ(result.ecRemaining, 1000);
}

TEST_F(ProgressionTest, UnlockPaidWeaponDeductsEC) {
    const WeaponUnlockResult result = gProgression.unlockWeapon("ricochet_gun");
    ASSERT_TRUE(result.ok) << ProgressionErrorMessage(result.error);
    EXPECT_LT(result.ecRemaining, 1000);
}

TEST_F(ProgressionTest, UnlockAlreadyUnlockedWeaponFails) {
    ASSERT_TRUE(gProgression.unlockWeapon("short_gun").ok);
    const WeaponUnlockResult result = gProgression.unlockWeapon("short_gun");
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error, ProgressionError::AlreadyUnlocked);
}

TEST_F(ProgressionTest, UnlockUnknownWeaponFails) {
    const WeaponUnlockResult result = gProgression.unlockWeapon("nonexistent_weapon_xyz");
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error, ProgressionError::UnknownWeapon);
}

TEST_F(ProgressionTest, UnlockFailsWhenInsufficientEC) {
    const WeaponUnlockResult result = gProgression.unlockWeapon("decoy_gun");
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error, ProgressionError::InsufficientEC);
}

TEST_F(ProgressionTest, PurchaseUpgradeDeductsEC) {
    const char* branch = kMetaProgressionBranchKeys[static_cast<int>(TechBranch::ECBonus)];
    ASSERT_NE(branch, nullptr);

    const UpgradeMutationResult result = gProgression.purchaseUpgrade(branch, 1);
    ASSERT_TRUE(result.ok) << ProgressionErrorMessage(result.error);
    EXPECT_EQ(result.newLevel, 1);
    EXPECT_LT(result.ecTotal, 1000);
}

TEST_F(ProgressionTest, RespecRefundsAllBranchCosts) {
    const char* branch = kMetaProgressionBranchKeys[static_cast<int>(TechBranch::ECBonus)];
    ASSERT_NE(branch, nullptr);
    const UpgradeMutationResult purchase = gProgression.purchaseUpgrade(branch, 1);
    ASSERT_TRUE(purchase.ok);

    const UpgradeMutationResult result = gProgression.respec();
    ASSERT_TRUE(result.ok) << ProgressionErrorMessage(result.error);
    EXPECT_GT(result.ecRefunded, 0);
    EXPECT_GT(result.ecTotal, purchase.ecTotal);
}

TEST_F(ProgressionTest, RespecClearsAllBranches) {
    const char* branch = kMetaProgressionBranchKeys[static_cast<int>(TechBranch::ECBonus)];
    ASSERT_NE(branch, nullptr);
    ASSERT_TRUE(gProgression.purchaseUpgrade(branch, 1).ok);
    ASSERT_TRUE(gProgression.respec().ok);

    EXPECT_EQ(gLocalCache.meta["tech_tree"]["branches"].value(branch, -1), 0);
}

TEST_F(ProgressionTest, RespecApplies90PctHaircut) {
    const char* branch = kMetaProgressionBranchKeys[static_cast<int>(TechBranch::ECBonus)];
    ASSERT_NE(branch, nullptr);
    const UpgradeMutationResult purchase = gProgression.purchaseUpgrade(branch, 1);
    ASSERT_TRUE(purchase.ok);

    const UpgradeMutationResult result = gProgression.respec();
    ASSERT_TRUE(result.ok);
    const int expectedRefund = kBranchDefs[static_cast<int>(TechBranch::ECBonus)].costPerLevel * 9 / 10;
    EXPECT_EQ(result.ecRefunded, expectedRefund);
    EXPECT_EQ(result.ecTotal, purchase.ecTotal + expectedRefund);
}

TEST_F(ProgressionTest, RespecClampsEcInsteadOfOverflowing) {
    const char* branch = kMetaProgressionBranchKeys[static_cast<int>(TechBranch::ECBonus)];
    ASSERT_NE(branch, nullptr);
    gLocalCache.meta["ec"] = kMaxProgressionEC;
    gLocalCache.meta["tech_tree"]["branches"][branch] = 1;

    const UpgradeMutationResult result = gProgression.respec();

    ASSERT_TRUE(result.ok) << ProgressionErrorMessage(result.error);
    EXPECT_EQ(result.ecTotal, kMaxProgressionEC);
}

TEST_F(ProgressionTest, SellAllRefundPersistsEveryBranchAndCannotBeClaimedTwice) {
    ResetCacheWithEC(100000);
    gLocalCache.meta["unlocked_weapons"].push_back("ricochet_gun");
    int invested = 0;
    for (int i = 0; i < PlayerTechTree::kCount; ++i) {
        ASSERT_TRUE(gProgression.purchaseUpgrade(MetaProgressionBranchKey(i), 2).ok);
        invested += 2 * kBranchDefs[i].costPerLevel;
    }
    const auto sale = gProgression.respec();
    ASSERT_TRUE(sale.ok);
    EXPECT_EQ(sale.ecRefunded, invested * 9 / 10);
    EXPECT_EQ(sale.ecTotal, 100000 - invested + invested * 9 / 10);
    ASSERT_TRUE(gLocalCache.load());
    for (int i = 0; i < PlayerTechTree::kCount; ++i)
        EXPECT_EQ(gLocalCache.meta["tech_tree"]["branches"].value(MetaProgressionBranchKey(i), -1), 0);
    EXPECT_EQ(gLocalCache.meta["unlocked_weapons"].size(), 1);
    const auto again = gProgression.respec();
    ASSERT_TRUE(again.ok);
    EXPECT_EQ(again.ecRefunded, 0);
    EXPECT_EQ(again.ecTotal, sale.ecTotal);
}

TEST_F(ProgressionTest, NegativePurchaseCannotSellIndividualLevels) {
    const auto* key = MetaProgressionBranchKey(0);
    ASSERT_TRUE(gProgression.purchaseUpgrade(key, 2).ok);
    const auto before = gLocalCache.meta;
    const auto result = gProgression.purchaseUpgrade(key, -1);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error, ProgressionError::ValidationFailed);
    EXPECT_EQ(gLocalCache.meta, before);
}

TEST_F(ProgressionTest, RefreshWorldFromMetaScalesShipBaseStatsWithTechTree) {
    flecs::world world;
    world.component<PlayerTag>();
    world.component<MetaProgressionData>();
    world.component<PlayerShipSelection>();
    world.component<HPComponent>();
    world.component<PlayerStats>();
    world.component<MagnetState>();
    world.component<GameStats>();

    // Demolisher selected
    const auto& dDef = GetPlayerShipDefinition(PlayerShipId::Demolisher);
    auto player = world.entity("Player")
        .add<PlayerTag>()
        .set<PlayerShipSelection>({PlayerShipId::Demolisher})
        .set<HPComponent>({dDef.baseHp, dDef.baseHp})
        .set<PlayerStats>({dDef.baseSpeed, 192.f, 10.f, 4.5f})
        .set<MagnetState>({192.f, true})
        .set<GameStats>({})
        .set<MetaProgressionData>({});

    gProgressionService.refreshWorldFromMeta(world);
    EXPECT_FLOAT_EQ(player.get<HPComponent>().max, dDef.baseHp);
    EXPECT_FLOAT_EQ(player.get<PlayerStats>().speed, dDef.baseSpeed);
}


