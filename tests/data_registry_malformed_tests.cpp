#include "gtest/gtest.h"

#include "data/data_registry.hpp"
#include "nlohmann/json.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

namespace {
class MalformedDataTest : public ::testing::Test {
protected:
    fs::path dir;

    void SetUp() override {
        dir = fs::temp_directory_path() /
              ("spacevivor_data_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(dir);
        for (const auto& entry : fs::directory_iterator("data")) {
            if (entry.is_regular_file())
                fs::copy_file(entry.path(), dir / entry.path().filename(), fs::copy_options::overwrite_existing);
        }
        ASSERT_TRUE(fs::exists(dir / "weapons.json"));
    }

    void TearDown() override {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    nlohmann::json Read(const std::string& name) const {
        std::ifstream file(dir / name);
        return nlohmann::json::parse(file);
    }

    void Write(const std::string& name, const nlohmann::json& json) const {
        std::ofstream file(dir / name);
        file << json.dump(2);
    }

    std::string Dir() const { return dir.string(); }
};
} // namespace

TEST_F(MalformedDataTest, CopiedDataLoadsCleanly) {
    DataRegistry registry;
    registry.loadAll(Dir());
    EXPECT_TRUE(registry.isLoaded());
    EXPECT_GT(registry.enemyCount(), 0);
    EXPECT_FALSE(registry.getAllWeapons().empty());
    EXPECT_EQ(registry.getAudioConfig().maxConcurrentPerSound, 3);
    EXPECT_FLOAT_EQ(registry.getVFX().playerDeathDriftDuration, 1.2f);
    EXPECT_FLOAT_EQ(registry.getVFX().playerDeathFadeDuration, 0.45f);
    const auto json = Read("weapons.json");
    ASSERT_FALSE(json["weapons"].empty());
    EXPECT_EQ(registry.getAllWeapons().front().id, json["weapons"].front()["id"].get<int>());
}

TEST_F(MalformedDataTest, DirectorRejectsUnaffordablePricesAtomically) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    const auto generation = registry.generation();
    auto json = Read("enemies.json");
    for (auto& enemy : json["enemies"])
        if (enemy["id"] == "carrier")
            enemy["spawn_cost"] = 31;
    Write("enemies.json", json);
    registry.loadAll(Dir());
    EXPECT_EQ(registry.getEnemy("carrier").spawnCost, 6);
    EXPECT_EQ(registry.generation(), generation);
    DataRegistry fresh;
    fresh.loadAll(Dir());
    EXPECT_FALSE(fresh.isLoaded());
}

TEST_F(MalformedDataTest, DirectorRejectsInvalidTimingAndEconomics) {
    const auto originalDna = Read("environment_dna.json"), originalEnemies = Read("enemies.json");
    for (const char* key : {"spawn_interval", "pressure_sample_seconds", "rest_seconds"}) {
        auto dna = originalDna;
        dna["director"][key] = 0;
        Write("environment_dna.json", dna);
        DataRegistry fresh;
        fresh.loadAll(Dir());
        EXPECT_FALSE(fresh.isLoaded()) << key;
    }
    Write("environment_dna.json", originalDna);
    for (const char* key : {"spawn_cost", "unlock_level", "weight_decay"}) {
        auto enemies = originalEnemies;
        for (auto& enemy : enemies["enemies"])
            if (enemy["id"] == "mimic")
                enemy[key] = 0;
        Write("enemies.json", enemies);
        DataRegistry fresh;
        fresh.loadAll(Dir());
        EXPECT_FALSE(fresh.isLoaded()) << key;
    }
}

TEST_F(MalformedDataTest, RejectsInvalidNewEnemyMechanicsAtomically) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    auto json = Read("enemies.json");
    for (auto& enemy : json["enemies"])
        if (enemy["id"] == "carrier")
            enemy["mechanic"]["large_chance_max"] = -1;
    Write("enemies.json", json);
    registry.loadAll(Dir());
    EXPECT_TRUE(registry.isLoaded());
    EXPECT_FLOAT_EQ(registry.getEnemy("carrier").mechanic.largeChanceMax, .65f);
    DataRegistry fresh;
    fresh.loadAll(Dir());
    EXPECT_FALSE(fresh.isLoaded());
}

TEST_F(MalformedDataTest, WrongTypeRejectsReloadAndKeepsPreviousRegistry) {
    DataRegistry registry;
    registry.loadAll(Dir());
    const std::size_t originalCount = registry.getAllWeapons().size();
    auto json = Read("weapons.json");
    json["weapons"][0]["damage"] = "not a number";
    Write("weapons.json", json);

    registry.loadAll(Dir());

    EXPECT_TRUE(registry.isLoaded());
    EXPECT_EQ(registry.getAllWeapons().size(), originalCount);
}

TEST_F(MalformedDataTest, ZeroCooldownIsClampedAwayFromDivideByZero) {
    auto json = Read("weapons.json");
    const int id = json["weapons"][0]["id"].get<int>();
    json["weapons"][0]["cooldown"] = 0.0;
    Write("weapons.json", json);

    DataRegistry registry;
    registry.loadAll(Dir());

    ASSERT_TRUE(registry.isLoaded());
    EXPECT_GT(registry.getWeapon(id).cooldown, 0.f);
}

TEST_F(MalformedDataTest, UnknownTargetingRejectsAtomicReload) {
    DataRegistry registry;
    registry.loadAll(Dir());
    auto json = Read("weapons.json");
    const int id = json["weapons"][0]["id"].get<int>();
    const TargetingType original = registry.getWeapon(id).targeting;
    json["weapons"][0]["targeting"] = "no_such_targeting_mode";
    Write("weapons.json", json);

    registry.loadAll(Dir());

    EXPECT_TRUE(registry.isLoaded());
    EXPECT_EQ(registry.getWeapon(id).targeting, original);
}

// Systems call getEnemy() with these ids written in the code, and getEnemy() throws on a miss.
TEST_F(MalformedDataTest, InitialLoadRequiresEveryEnemyIdTheCodeLooksUp) {
    const auto original = Read("enemies.json");
    for (const char* id : {"collector", "carrier", "toxic", "bomber", "sonic"}) {
        SCOPED_TRACE(id);
        auto json = original;
        json["enemies"] = nlohmann::json::array();
        for (const auto& enemy : original["enemies"])
            if (enemy["id"] != id)
                json["enemies"].push_back(enemy);
        ASSERT_EQ(json["enemies"].size() + 1, original["enemies"].size());
        Write("enemies.json", json);
        DataRegistry registry;
        registry.loadAll(Dir());
        EXPECT_FALSE(registry.isLoaded());
    }
}

TEST_F(MalformedDataTest, SyntaxErrorInRequiredFileFailsInitialLoad) {
    std::ofstream file(dir / "enemies.json");
    file << "{ broken";
    file.close();

    DataRegistry registry;
    registry.loadAll(Dir());
    EXPECT_FALSE(registry.isLoaded());
}

TEST_F(MalformedDataTest, MissingRequiredFileFailsInitialLoad) {
    fs::remove(dir / "weapons.json");
    DataRegistry registry;
    registry.loadAll(Dir());
    EXPECT_FALSE(registry.isLoaded());
}

TEST_F(MalformedDataTest, MissingOptionalFileUsesDefaults) {
    fs::remove(dir / "vfx_config.json");
    DataRegistry registry;
    registry.loadAll(Dir());
    EXPECT_TRUE(registry.isLoaded());
    EXPECT_GT(registry.getVFX().hitStopDuration, 0.f);
}

TEST_F(MalformedDataTest, SyntaxErrorInOptionalFileFailsInitialLoad) {
    std::ofstream file(dir / "vfx_config.json");
    file << "{ broken";
    file.close();
    DataRegistry registry;
    registry.loadAll(Dir());
    EXPECT_FALSE(registry.isLoaded());
}

TEST_F(MalformedDataTest, UnknownLookupsFailLoud) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    EXPECT_THROW(registry.getEnemy("no_such_enemy"), std::out_of_range);
    EXPECT_THROW(registry.getWeapon(999999), std::out_of_range);
}

TEST_F(MalformedDataTest, UnknownUltimateLinkRejectsReload) {
    DataRegistry registry;
    registry.loadAll(Dir());
    const int originalUltimate = registry.getWeapon(0).ultimateDefId;
    auto json = Read("weapons.json");
    json["weapons"][0]["ultimate_def_id"] = 999999;
    Write("weapons.json", json);

    registry.loadAll(Dir());

    EXPECT_TRUE(registry.isLoaded());
    EXPECT_EQ(registry.getWeapon(0).ultimateDefId, originalUltimate);
}

TEST_F(MalformedDataTest, AoeAndRicochetCombinationRejectsReload) {
    DataRegistry registry;
    registry.loadAll(Dir());
    const std::size_t originalCount = registry.getAllWeapons().size();
    auto json = Read("weapons.json");
    json["weapons"][0]["effects"] = nlohmann::json::array({
        {{"type", "aoe"}, {"p1", 40.0}, {"p2", 0.5}},
        {{"type", "ricochet"}, {"p1", 2.0}, {"p2", 0.08}},
    });
    Write("weapons.json", json);

    registry.loadAll(Dir());

    EXPECT_TRUE(registry.isLoaded());
    EXPECT_EQ(registry.getAllWeapons().size(), originalCount);
    EXPECT_NE(registry.getWeapon(0).effects.front().type, BulletEffectType::AOE);
}

TEST_F(MalformedDataTest, MissingEnemyGemWeightsRejectsReload) {
    DataRegistry registry;
    registry.loadAll(Dir());
    const float originalW1 = registry.getEnemy("mimic").gemWeights[0];
    auto json = Read("enemies.json");
    json["enemies"][0].erase("gem_weights");
    Write("enemies.json", json);

    registry.loadAll(Dir());

    EXPECT_TRUE(registry.isLoaded());
    EXPECT_FLOAT_EQ(registry.getEnemy("mimic").gemWeights[0], originalW1);
}

TEST_F(MalformedDataTest, ReloadCommitsTogetherAndRestoresMissingOptionalDefaults) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    auto balance = Read("balance_config.json");
    auto audio = Read("audio.json");
    auto weapons = Read("weapons.json");
    balance["player"]["hp"] = 321.f;
    audio["config"]["max_concurrent_per_sound"] = 7;
    weapons["weapons"][0]["damage"] = 123.f;
    Write("balance_config.json", balance);
    Write("audio.json", audio);
    Write("weapons.json", weapons);
    registry.loadAll(Dir());
    EXPECT_FLOAT_EQ(registry.getPlayer().hp, 321.f);
    EXPECT_EQ(registry.getAudioConfig().maxConcurrentPerSound, 7);
    EXPECT_FLOAT_EQ(registry.getWeapon(weapons["weapons"][0]["id"].get<int>()).damage, 123.f);

    balance["player"]["hp"] = 999.f;
    Write("balance_config.json", balance);
    Write("weapons.json", {{"weapons", "wrong type"}});
    registry.loadAll(Dir());
    EXPECT_FLOAT_EQ(registry.getPlayer().hp, 321.f);
    EXPECT_EQ(registry.getAudioConfig().maxConcurrentPerSound, 7);
    EXPECT_FLOAT_EQ(registry.getWeapon(weapons["weapons"][0]["id"].get<int>()).damage, 123.f);

    Write("weapons.json", weapons);
    fs::remove(dir / "audio.json");
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    EXPECT_FLOAT_EQ(registry.getPlayer().hp, 999.f);
    EXPECT_EQ(registry.getAudioConfig().maxConcurrentPerSound, DataRegistry{}.getAudioConfig().maxConcurrentPerSound);
}

TEST_F(MalformedDataTest, ActiveAbilitiesLoadShippedValues) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    const auto& abilities = registry.getActiveAbilities();
    EXPECT_GE(abilities.overclock.haste, 1.f);
    EXPECT_GT(abilities.timeFreeze.duration, 0.f);
    EXPECT_GT(abilities.suppression.duration, 0.f);
}

TEST_F(MalformedDataTest, ActiveAbilitiesRejectOutOfRangeValuesAtomically) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    const auto generation = registry.generation();
    const auto original = Read("active_abilities.json");

    const std::pair<const char*, const char*> bad[] = {{"overclock", "haste"},
                                                       {"overclock", "duration"},
                                                       {"time_freeze", "boss_damage_taken_mult"},
                                                       {"suppression", "boss_duration_mult"}};
    const float values[][2] = {{0.5f, 99.f}, {0.f, 9999.f}, {-1.f, 2.f}, {-1.f, 2.f}};
    for (int i = 0; i < 4; ++i) {
        for (float value : values[i]) {
            auto json = original;
            json[bad[i].first][bad[i].second] = value;
            Write("active_abilities.json", json);
            registry.loadAll(Dir());
            EXPECT_EQ(registry.generation(), generation) << bad[i].first << '.' << bad[i].second;
        }
    }

    auto json = original;
    json["suppression"]["resume_grace_min"] = 2.0;
    json["suppression"]["resume_grace_max"] = 1.0;
    Write("active_abilities.json", json);
    registry.loadAll(Dir());
    EXPECT_EQ(registry.generation(), generation);
}

TEST_F(MalformedDataTest, InitialLoadRequiresEveryShipStarterWeapon) {
    auto json = Read("weapons.json");
    auto& weapons = json["weapons"];
    for (auto it = weapons.begin(); it != weapons.end();) {
        const int id = (*it)["id"].get<int>();
        it = (id == 2 || id == 22) ? weapons.erase(it) : it + 1;
    }
    Write("weapons.json", json);

    DataRegistry fresh;
    fresh.loadAll(Dir());
    EXPECT_FALSE(fresh.isLoaded());
}

TEST_F(MalformedDataTest, ReloadKeepsWeaponIdsEntitiesMayHold) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    const auto generation = registry.generation();
    const std::size_t originalCount = registry.getAllWeapons().size();

    // Seed gun and its ultimate are no ship's starter, so only the reload rule protects them.
    auto json = Read("weapons.json");
    auto& weapons = json["weapons"];
    for (auto it = weapons.begin(); it != weapons.end();) {
        const int id = (*it)["id"].get<int>();
        it = (id == 4 || id == 24) ? weapons.erase(it) : it + 1;
    }
    Write("weapons.json", json);
    registry.loadAll(Dir());

    EXPECT_EQ(registry.generation(), generation);
    EXPECT_EQ(registry.getAllWeapons().size(), originalCount);
    EXPECT_NO_THROW(registry.getWeapon(4));
    EXPECT_NO_THROW(registry.getWeapon(24));
}

TEST_F(MalformedDataTest, ReloadStillAcceptsNewWeaponsAndChangedNumbers) {
    DataRegistry registry;
    registry.loadAll(Dir());
    ASSERT_TRUE(registry.isLoaded());
    const auto generation = registry.generation();

    auto json = Read("weapons.json");
    json["weapons"][0]["damage"] = 123.f;
    auto added = json["weapons"][0];
    added["id"] = 28;
    added["key"] = "reload_test_gun_ultimate";
    added["name"] = "reload_test_gun_ultimate";
    added.erase("ultimate_def_id");
    json["weapons"].push_back(added);
    Write("weapons.json", json);
    registry.loadAll(Dir());

    EXPECT_EQ(registry.generation(), generation + 1);
    EXPECT_FLOAT_EQ(registry.getWeapon(json["weapons"][0]["id"].get<int>()).damage, 123.f);
    EXPECT_NO_THROW(registry.getWeapon(28));
}
