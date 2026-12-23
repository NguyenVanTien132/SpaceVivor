#pragma once

#include "data/data_types.hpp"
#include <array>
#include <string>
#include <unordered_map>

// Singleton registry: loads and validates a complete JSON snapshot before the
// main loop. Hot reload commits atomically; an invalid snapshot leaves the last
// valid registry intact. Gameplay only holds getter references within a frame;
// hot reload commits before world progression begins.
class DataRegistry {
public:
    // Parse every gameplay data file from dataDir. Initial failure leaves the
    // registry unloaded; reload failure preserves the previous valid snapshot.
    void loadAll(const std::string& dataDir);

    // Unknown enemy/weapon IDs throw std::out_of_range instead of substituting
    // unrelated fallback records.
    const EnemyData& getEnemy(const std::string& id) const;
    const std::unordered_map<std::string, EnemyData>& getAllEnemies() const { return enemies_; }
    const PlayerData& getPlayer() const;
    const GemTierData& getGemTier(int tier) const;
    const CameraData& getCamera() const;
    const PhysicsData& getPhysics() const;
    const MagnetConfigData& getMagnet() const;
    const HealthPickupConfigData& getHealthPickup() const;
    const MagnetBoostConfigData& getMagnetBoost() const;
    const EnvironmentDNAData& getEnvironmentDNA() const;
    const ECFormulaData& getECFormula() const;
    const GemVisualsData& getGemVisuals() const;
    const GemDropConfigData& getGemDrop() const;
    const ContactDamageData& getContactDamage() const;
    const EnemyDashDamageReductionData& getEnemyDashDamageReduction() const { return enemyDashDamageReduction_; }
    const HazardTuningData& getHazards() const { return hazards_; }
    // Test hook: pins hazard tuning so mechanics tests do not depend on balance values.
    void setHazardTuning(const HazardTuningData& hazards) { hazards_ = hazards; }
    const VFXConfigData& getVFX() const;
    const UpgradeTuningData& getUpgradeTuning() const { return upgrades_; }
    const AudioConfigData& getAudioConfig() const;
    const BulletEffectDefaultsData& getBulletEffectDefaults() const;
    const BossAbilitiesConfigData& getBossAbilities() const;
    const AiConfigData& getAiConfig() const;
    const ActiveAbilitiesData& getActiveAbilities() const { return activeAbilities_; }
    // Weapon definitions loaded from weapons.json.
    const WeaponDef& getWeapon(int id) const;
    const std::vector<WeaponDef>& getAllWeapons() const { return weapons_; }
    float worldSizeScale() const { return player_.visualSize / 24.f; }
    float worldSpeedScale() const { return worldSpeedScale_; }
    bool isLoaded() const { return loaded_; }
    uint64_t generation() const { return generation_; }
    int enemyCount() const { return static_cast<int>(enemies_.size()); }

private:
    float worldSpeedScale_ = 1.f;
    bool validateLinks() const;
    bool applyArcadeBalance(const std::string& path);
    bool loadEnemies(const std::string& path);
    bool loadBalanceConfig(const std::string& path);
    bool loadEnvironmentDNA(const std::string& path);
    bool loadWeapons(const std::string& path);
    bool loadVFXConfig(const std::string& path);
    bool loadUpgrades(const std::string& path);
    bool loadAudioConfig(const std::string& path);
    bool loadBulletEffects(const std::string& path);
    bool loadBossAbilities(const std::string& path);
    bool loadAiConfig(const std::string& path);
    bool loadActiveAbilities(const std::string& path);
    std::unordered_map<std::string, EnemyData> enemies_;
    PlayerData player_;
    CameraData camera_;
    PhysicsData physics_;
    MagnetConfigData magnet_;
    HealthPickupConfigData healthPickup_;
    MagnetBoostConfigData magnetBoostCfg_;
    EnvironmentDNAData dna_;
    std::array<GemTierData, 3> gemTiers_;
    std::vector<WeaponDef> weapons_;
    ECFormulaData ecFormula_;
    GemVisualsData gemVisuals_;
    GemDropConfigData gemDropCfg_;
    ContactDamageData contactDamage_;
    EnemyDashDamageReductionData enemyDashDamageReduction_;
    HazardTuningData hazards_;
    VFXConfigData vfx_;
    UpgradeTuningData upgrades_;
    AudioConfigData audioConfig_;
    BulletEffectDefaultsData bulletEffectDefaults_;
    BossAbilitiesConfigData bossAbilities_;
    AiConfigData aiConfig_;
    ActiveAbilitiesData activeAbilities_;
    bool loaded_ = false;
    uint64_t generation_ = 0;

    // Fallback retained only for the bounded gem-tier accessor.
    static const GemTierData kFallbackGemTier;
};

extern DataRegistry gDataRegistry;
