// tests/local_cache_tests.cpp
// Disk-persistence tests for LocalCache (src/progression/local_cache.cpp): missing
// file, save->load round-trip through the profile<->meta codec, corrupt-file
// quarantine, save-blocking after corruption, and the atomic temp-file replace.
// These exercise the real filesystem paths that the in-memory progression
// manager tests deliberately skip.

#include "gtest/gtest.h"
#include "progression/local_cache.hpp"
#include "progression/progression_json.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
const std::string kTestPath = "save/local_cache_ut.json";

void RemoveAll(const std::string& base) {
    std::error_code ec;
    std::filesystem::remove(base, ec);
    std::filesystem::remove(base + ".tmp", ec);
    std::filesystem::remove(base + ".corrupt", ec);
}

void WriteRaw(const std::string& path, const std::string& contents) {
    std::filesystem::path p(path);
    if (p.has_parent_path())
        std::filesystem::create_directories(p.parent_path());
    std::ofstream f(path, std::ios::trunc);
    f << contents;
}
} // namespace

class LocalCacheDiskTest : public ::testing::Test {
protected:
    std::string originalPath_;

    void SetUp() override {
        originalPath_ = gLocalCache.getPath();
        RemoveAll(kTestPath);
        gLocalCache.setPath(kTestPath);
        gLocalCache.clear(); // resets loaded_/saveBlocked_/loadStatus_ and removes file
    }

    void TearDown() override {
        RemoveAll(kTestPath);
        gLocalCache.setPath(originalPath_);
    }
};

TEST_F(LocalCacheDiskTest, LoadMissingFileReportsMissingNotCorrupt) {
    RemoveAll(kTestPath); // ensure absent
    bool ok = gLocalCache.load();
    EXPECT_FALSE(ok);
    EXPECT_FALSE(gLocalCache.isLoaded());
    EXPECT_TRUE(gLocalCache.hasUsableMeta()); // Missing != Corrupt
}

TEST_F(LocalCacheDiskTest, SaveThenLoadRoundTripsProgression) {
    // Author a meta object and persist it.
    gLocalCache.meta = nlohmann::json::object();
    EnsureProgressionMetaShape(gLocalCache.meta);
    gLocalCache.meta["ec"] = 1234;
    gLocalCache.meta["stats"]["best_score"] = 7;
    gLocalCache.meta["unlocked_weapons"] = nlohmann::json::array({"ricochet_gun"});

    ASSERT_TRUE(gLocalCache.save());
    EXPECT_TRUE(std::filesystem::exists(kTestPath));

    // Drop in-memory state and reload from disk.
    gLocalCache.meta = nlohmann::json::object();
    ASSERT_TRUE(gLocalCache.load());
    EXPECT_TRUE(gLocalCache.isLoaded());

    EXPECT_EQ(gLocalCache.meta.value("ec", 0), 1234);
    EXPECT_EQ(gLocalCache.meta["stats"].value("best_score", 0), 7);
    const auto& unlocked = gLocalCache.meta["unlocked_weapons"];
    ASSERT_TRUE(unlocked.is_array());
    EXPECT_NE(std::find(unlocked.begin(), unlocked.end(), "ricochet_gun"), unlocked.end());
}

TEST_F(LocalCacheDiskTest, SecondSaveReplacesExistingProfile) {
    gLocalCache.meta = nlohmann::json::object();
    EnsureProgressionMetaShape(gLocalCache.meta);
    gLocalCache.meta["ec"] = 100;
    ASSERT_TRUE(gLocalCache.save());

    // This is the critical Windows path: the destination now exists. The second
    // save must replace it rather than failing at the rename/commit step.
    gLocalCache.meta["ec"] = 275;
    gLocalCache.meta["stats"]["best_score"] = 42;
    ASSERT_TRUE(gLocalCache.save());
    EXPECT_FALSE(std::filesystem::exists(kTestPath + ".tmp"));

    gLocalCache.meta = nlohmann::json::object();
    ASSERT_TRUE(gLocalCache.load());
    EXPECT_EQ(gLocalCache.meta.value("ec", 0), 275);
    EXPECT_EQ(gLocalCache.meta["stats"].value("best_score", 0), 42);
}

TEST_F(LocalCacheDiskTest, LoadRemovesRetiredUpgradeDataFromDiskWithoutRefund) {
    WriteRaw(kTestPath, R"({
        "ec": 1200,
        "techTree": {
            "all_damage": 3,
            "rerolls": 2,
            "banishes": 1,
            "base_hp": 4
        }
    })");

    ASSERT_TRUE(gLocalCache.load());

    std::ifstream file(kTestPath);
    nlohmann::json saved;
    file >> saved;
    EXPECT_EQ(saved.value("ec", 0), 1200);
    EXPECT_EQ(saved["tech_tree"]["branches"].value("all_damage", 0), 3);
    EXPECT_EQ(saved["tech_tree"]["branches"].value("base_hp", 0), 4);
    EXPECT_FALSE(saved["tech_tree"]["branches"].contains("rerolls"));
    EXPECT_FALSE(saved["tech_tree"]["branches"].contains("banishes"));
    EXPECT_FALSE(saved.contains("techTree"));
}

TEST_F(LocalCacheDiskTest, ValidJsonWithWrongTypesLoadsAsSanitizedProfile) {
    WriteRaw(kTestPath, R"({
        "ec": "many",
        "stats": {"best_score": []},
        "tech_tree": {"branches": {"all_damage": {}}},
        "unlocked_weapons": 7
    })");

    ASSERT_TRUE(gLocalCache.load());
    EXPECT_TRUE(gLocalCache.hasUsableMeta());
    EXPECT_EQ(gLocalCache.meta.value("ec", -1), 0);
    EXPECT_EQ(gLocalCache.meta["tech_tree"]["branches"].value("all_damage", -1), 0);
    EXPECT_TRUE(gLocalCache.meta["unlocked_weapons"].is_array());
}

TEST_F(LocalCacheDiskTest, SaveLeavesNoTempFile) {
    gLocalCache.meta = nlohmann::json::object();
    EnsureProgressionMetaShape(gLocalCache.meta);
    ASSERT_TRUE(gLocalCache.save());
    EXPECT_FALSE(std::filesystem::exists(kTestPath + ".tmp")) << "atomic write must not leave a .tmp behind";
}

TEST_F(LocalCacheDiskTest, SaveFailsGracefullyWhenParentPathIsAFile) {
    const std::string blockingParent = "save/local_cache_parent_file";
    const std::string blockedPath = blockingParent + "/profile.json";
    std::error_code ec;
    std::filesystem::remove(blockingParent, ec);

    {
        std::ofstream parent(blockingParent, std::ios::trunc);
        ASSERT_TRUE(parent.is_open());
    }

    gLocalCache.setPath(blockedPath);
    gLocalCache.meta = nlohmann::json::object();
    EnsureProgressionMetaShape(gLocalCache.meta);

    bool saved = true;
    EXPECT_NO_THROW(saved = gLocalCache.save());
    EXPECT_FALSE(saved);
    EXPECT_FALSE(std::filesystem::exists(blockedPath));

    gLocalCache.setPath(kTestPath);
    std::filesystem::remove(blockingParent, ec);
}

TEST_F(LocalCacheDiskTest, CorruptFileIsQuarantinedAndBlocksSave) {
    WriteRaw(kTestPath, "{ this is not valid json ]]");

    bool ok = gLocalCache.load();
    EXPECT_FALSE(ok);
    EXPECT_FALSE(gLocalCache.hasUsableMeta()); // Corrupt

    // Original quarantined aside; primary path no longer holds the bad file.
    EXPECT_TRUE(std::filesystem::exists(kTestPath + ".corrupt"));
    EXPECT_FALSE(std::filesystem::exists(kTestPath));

    // Saving is blocked so we never overwrite a profile we failed to read.
    EXPECT_FALSE(gLocalCache.save());
}
