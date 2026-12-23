#include "data/data_registry.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <cmath>

DataRegistry gDataRegistry;

const GemTierData DataRegistry::kFallbackGemTier = {};

// Public

void DataRegistry::loadAll(const std::string& dataDir) {
    // Normalise dir separator
    std::string dir = dataDir;
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
        dir += '/';

    DataRegistry next;
    const bool okEnemies = next.loadEnemies(dir + "enemies.json");
    const bool okEnvironment = next.loadEnvironmentDNA(dir + "environment_dna.json");
    const bool okWeapons = next.loadWeapons(dir + "weapons.json");
    const bool okUpgrades = next.loadUpgrades(dir + "upgrades.json");
    const bool okVfx = next.loadVFXConfig(dir + "vfx_config.json");
    const bool okAudio = next.loadAudioConfig(dir + "audio.json");
    const bool okBulletEffects = next.loadBulletEffects(dir + "bullet_effects.json");
    const bool okBossAbilities = next.loadBossAbilities(dir + "boss_abilities.json");
    const bool okAiConfig = next.loadAiConfig(dir + "ai_config.json");
    const bool okAbilities = next.loadActiveAbilities(dir + "active_abilities.json");

    const bool parsed = okEnemies && okEnvironment && okWeapons && okUpgrades && okVfx && okAudio &&
                        okBulletEffects && okBossAbilities && okAiConfig && okAbilities;
    bool accepted = parsed && next.applyArcadeBalance(dir + "arcade_balance.json") &&
                    next.loadBalanceConfig(dir + "balance_config.json") && next.validateLinks();
    // Weapon slots and pickups in a running game keep the ids they were given, and
    // getWeapon() throws on an unknown one. A reload may change or add weapons, not drop them.
    for (const WeaponDef& held : weapons_) {
        if (accepted && std::none_of(next.weapons_.begin(), next.weapons_.end(),
                                     [&held](const WeaponDef& weapon) { return weapon.id == held.id; })) {
            std::cerr << "[DataRegistry] ERROR: reload removes weapon id " << held.id << '\n';
            accepted = false;
        }
    }
    if (!accepted) {
        std::cerr << "[DataRegistry] ERROR: rejected data reload; keeping the "
                     "last complete registry\n";
        return;
    }
    // Publish the complete validated value, including any future config fields.
    // Keep this registry object's address stable for the ECS resource reference.
    next.loaded_ = true;
    next.generation_ = generation_ + 1;
    *this = std::move(next);
}

bool DataRegistry::validateLinks() const {
    bool valid = true;
    bool startingPool = false;
    for (const auto& [id, enemy] : enemies_) {
        if (id == "boss" || id == "collector" || enemy.baseWeight <= 0.f)
            continue;
        startingPool |= enemy.unlockLevel == 1;
        if (enemy.spawnCost > dna_.scaling.budgetCap) {
            std::cerr << "[DataRegistry] ERROR: price exceeds budget capacity for '" << id << "'\n";
            valid = false;
        }
    }
    if (!startingPool || !std::isfinite(dna_.scaling.budgetBase) || dna_.scaling.budgetBase <= 0.f) {
        std::cerr << "[DataRegistry] ERROR: director requires a starting pool and positive income\n";
        valid = false;
    }
    // Every id the code passes to getEnemy() by name; that call throws on a missing id.
    const char* requiredEnemies[] = {"mimic",     "beta",    "hollow", "gamma",  "boss",
                                     "collector", "carrier", "toxic",  "bomber", "sonic"};
    for (const char* id : requiredEnemies) {
        if (enemies_.find(id) == enemies_.end()) {
            std::cerr << "[DataRegistry] ERROR: missing required enemy id '" << id << "'\n";
            valid = false;
        }
    }

    std::unordered_set<int> weaponIds;
    std::unordered_set<std::string> weaponKeys;
    for (const WeaponDef& weapon : weapons_) {
        if (weapon.id < 0 || weapon.key.empty() || weapon.name.empty()) {
            std::cerr << "[DataRegistry] ERROR: weapon requires non-negative id, "
                         "key, and name\n";
            valid = false;
        }
        if (!weaponIds.insert(weapon.id).second) {
            std::cerr << "[DataRegistry] ERROR: duplicate weapon id " << weapon.id << '\n';
            valid = false;
        }
        if (!weaponKeys.insert(weapon.key).second) {
            std::cerr << "[DataRegistry] ERROR: duplicate weapon key '" << weapon.key << "'\n";
            valid = false;
        }
    }
    for (const WeaponDef& weapon : weapons_) {
        bool hasAoe = false;
        bool hasRicochet = false;
        for (const EffectDef& effect : weapon.effects) {
            hasAoe |= effect.type == BulletEffectType::AOE;
            hasRicochet |= effect.type == BulletEffectType::Ricochet;
        }
        if (hasAoe && hasRicochet) {
            std::cerr << "[DataRegistry] ERROR: weapon '" << weapon.key
                      << "' combines unsupported AOE and ricochet effects\n";
            valid = false;
        }
        if (weapon.id >= 0 && weapon.id < kUltimateIdOffset && weapon.ultimateDefId < 0) {
            std::cerr << "[DataRegistry] ERROR: base weapon '" << weapon.key << "' has no ultimate link\n";
            valid = false;
        }
        if (weapon.ultimateDefId >= 0 && weaponIds.find(weapon.ultimateDefId) == weaponIds.end()) {
            std::cerr << "[DataRegistry] ERROR: base weapon '" << weapon.key << "' links unknown ultimate id "
                      << weapon.ultimateDefId << '\n';
            valid = false;
        }
    }
    // Starter weapons of the three ships in kPlayerShipDefinitions.
    for (const int id : {0, 2, 3}) {
        if (weaponIds.find(id) == weaponIds.end()) {
            std::cerr << "[DataRegistry] ERROR: starting weapon id " << id << " is missing\n";
            valid = false;
        }
    }
    return valid;
}

const EnemyData& DataRegistry::getEnemy(const std::string& id) const {
    auto it = enemies_.find(id);
    if (it == enemies_.end()) {
        throw std::out_of_range("DataRegistry: unknown enemy id '" + id + "'");
    }
    return it->second;
}

const PlayerData& DataRegistry::getPlayer() const {
    return player_;
}

const GemTierData& DataRegistry::getGemTier(int tier) const {
    if (tier < 1 || tier > 3) {
        std::cerr << "[DataRegistry] WARNING: gem tier " << tier << " out of range [1,3]\n";
        return kFallbackGemTier;
    }
    return gemTiers_[tier - 1];
}

const CameraData& DataRegistry::getCamera() const {
    return camera_;
}

const PhysicsData& DataRegistry::getPhysics() const {
    return physics_;
}

const MagnetConfigData& DataRegistry::getMagnet() const {
    return magnet_;
}

const HealthPickupConfigData& DataRegistry::getHealthPickup() const {
    return healthPickup_;
}

const MagnetBoostConfigData& DataRegistry::getMagnetBoost() const {
    return magnetBoostCfg_;
}

const EnvironmentDNAData& DataRegistry::getEnvironmentDNA() const {
    return dna_;
}

const ECFormulaData& DataRegistry::getECFormula() const {
    return ecFormula_;
}
const GemVisualsData& DataRegistry::getGemVisuals() const {
    return gemVisuals_;
}
const GemDropConfigData& DataRegistry::getGemDrop() const {
    return gemDropCfg_;
}
const ContactDamageData& DataRegistry::getContactDamage() const {
    return contactDamage_;
}
const VFXConfigData& DataRegistry::getVFX() const {
    return vfx_;
}
const AudioConfigData& DataRegistry::getAudioConfig() const {
    return audioConfig_;
}
const BulletEffectDefaultsData& DataRegistry::getBulletEffectDefaults() const {
    return bulletEffectDefaults_;
}
const BossAbilitiesConfigData& DataRegistry::getBossAbilities() const {
    return bossAbilities_;
}
const AiConfigData& DataRegistry::getAiConfig() const {
    return aiConfig_;
}

const WeaponDef& DataRegistry::getWeapon(int id) const {
    const auto found =
        std::find_if(weapons_.begin(), weapons_.end(), [id](const WeaponDef& weapon) { return weapon.id == id; });
    if (found != weapons_.end())
        return *found;
    throw std::out_of_range("DataRegistry: unknown weapon id " + std::to_string(id));
}
