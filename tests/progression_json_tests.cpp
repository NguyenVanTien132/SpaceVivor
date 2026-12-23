#include "gtest/gtest.h"
#include "progression/progression_json.hpp"

#include <cstdint>
#include <limits>

TEST(ProgressionJsonTest, MetaAndProfileRoundTrip) {
    nlohmann::json profile = {
        {"ec", 1200},
        {"bestScore", 9},
        {"techTree", {{"all_damage", 3}, {"rerolls", 2}, {"banishes", 1}, {"base_hp", 4}}},
        {"unlockedWeapons", nlohmann::json::array({"ricochet_gun"})},
        {"futureField", {{"preserved", true}}},
    };

    nlohmann::json meta = BuildMetaJsonFromProfile(profile);
    EXPECT_EQ(meta.value("ec", 0), 1200);
    const auto& branches = meta["tech_tree"]["branches"];
    EXPECT_EQ(branches.value("all_damage", 0), 3);
    EXPECT_EQ(branches.value("base_hp", 0), 4);
    EXPECT_FALSE(meta["tech_tree"].contains("reroll_stock"));
    EXPECT_FALSE(meta["tech_tree"].contains("banish_stock"));
    EXPECT_FALSE(branches.contains("rerolls"));
    EXPECT_FALSE(branches.contains("banishes"));

    nlohmann::json roundTrip = BuildProfileJsonFromMeta(meta, profile);
    EXPECT_EQ(roundTrip["stats"].value("best_score", 0), 9);
    ASSERT_TRUE(roundTrip["unlocked_weapons"].is_array());
    EXPECT_EQ(roundTrip["unlocked_weapons"].size(), 1);
    ASSERT_TRUE(roundTrip.contains("futureField"));
    EXPECT_TRUE(roundTrip["futureField"].value("preserved", false));
    EXPECT_EQ(roundTrip["tech_tree"]["branches"].value("all_damage", 0), 3);
    EXPECT_EQ(roundTrip["tech_tree"]["branches"].value("base_hp", 0), 4);
    EXPECT_FALSE(roundTrip["tech_tree"]["branches"].contains("rerolls"));
    EXPECT_FALSE(roundTrip["tech_tree"]["branches"].contains("banishes"));
    EXPECT_FALSE(roundTrip.contains("bestScore"));
    EXPECT_FALSE(roundTrip.contains("techTree"));
    EXPECT_FALSE(roundTrip.contains("unlockedWeapons"));
}

TEST(ProgressionJsonTest, CanonicalSnakeCaseRoundTripIsStable) {
    const nlohmann::json profile = {
        {"ec", 42},
        {"stats", {{"best_score", 7}, {"future_stat", true}}},
        {"tech_tree", {{"branches", {{"all_damage", 2}}}, {"future_tree", 3}}},
        {"unlocked_weapons", nlohmann::json::array({"bomb_gun"})},
    };

    const auto canonical = BuildProfileJsonFromMeta(BuildMetaJsonFromProfile(profile), profile);

    EXPECT_EQ(canonical, profile);
}

TEST(ProgressionJsonTest, MalformedAndHugeValuesAreSanitized) {
    const nlohmann::json profile = {
        {"ec", std::numeric_limits<std::uint64_t>::max()},
        {"stats", {{"best_score", "bad"}}},
        {"tech_tree", {{"branches", {{"all_damage", "bad"}}}}},
        {"unlocked_weapons", nlohmann::json::array({"bomb_gun", 7, nullptr})},
    };

    const auto meta = BuildMetaJsonFromProfile(profile);

    EXPECT_EQ(meta.value("ec", 0), kMaxProgressionEC);
    EXPECT_EQ(meta["stats"].value("best_score", -1), 0);
    EXPECT_EQ(meta["tech_tree"]["branches"].value("all_damage", -1), 0);
    ASSERT_TRUE(meta["unlocked_weapons"].is_array());
    EXPECT_EQ(meta["unlocked_weapons"], nlohmann::json::array({"bomb_gun"}));
}

TEST(ProgressionJsonTest, BranchIntegerBoundsAndUnknownFieldsStayCompatible) {
    nlohmann::json meta = {{"tech_tree",
                            {{"branches",
                              {{"all_damage", std::numeric_limits<std::uint64_t>::max()},
                               {"base_hp", std::numeric_limits<std::int64_t>::min()},
                               {"move_speed", 2.5},
                               {"future_bool", true},
                               {"future_null", nullptr},
                               {"future_object", nlohmann::json::object()},
                               {"future_valid", 17}}}}}};
    EnsureProgressionMetaShape(meta);
    const auto& branches = meta["tech_tree"]["branches"];
    EXPECT_EQ(branches["all_damage"], std::numeric_limits<int>::max());
    for (const char* key : {"base_hp", "move_speed", "future_bool", "future_null", "future_object"})
        EXPECT_EQ(branches[key], 0) << key;
    EXPECT_EQ(branches["future_valid"], 17);
    const auto once = meta;
    EnsureProgressionMetaShape(meta);
    EXPECT_EQ(meta, once);
}
