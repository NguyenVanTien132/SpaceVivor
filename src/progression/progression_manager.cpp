#include "progression/progression_manager.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

#include "components/meta_progression_codec.hpp"
#include "data/data_registry.hpp"
#include "progression/local_cache.hpp"
#include "progression/progression_json.hpp"
#include "progression/tech_tree.hpp"

LocalProgressionManager gProgression;

namespace {
int FindBranchIndex(const std::string& key) {
    for (int i = 0; i < PlayerTechTree::kCount; ++i)
        if (kMetaProgressionBranchKeys[i] && key == kMetaProgressionBranchKeys[i])
            return i;
    return -1;
}

const WeaponDef* FindWeaponByKey(const std::string& weaponKey) {
    for (const auto& weapon : gDataRegistry.getAllWeapons())
        if (weapon.key == weaponKey)
            return &weapon;
    return nullptr;
}

template <typename Mutator> bool SaveMetaMutation(Mutator&& mutator) {
    nlohmann::json candidate = gLocalCache.meta;
    EnsureProgressionMetaShape(candidate);
    mutator(candidate);
    return CommitMetaWithRollback(candidate);
}
} // namespace

const char* ProgressionErrorMessage(ProgressionError error) {
    switch (error) {
    case ProgressionError::None:
        return "";
    case ProgressionError::UnknownWeapon:
        return "Unknown weapon";
    case ProgressionError::InsufficientEC:
        return "Not enough EC";
    case ProgressionError::AlreadyUnlocked:
        return "Already unlocked";
    case ProgressionError::InvalidBranch:
        return "Invalid branch";
    case ProgressionError::ValidationFailed:
        return "Invalid level change";
    case ProgressionError::SaveFailed:
        return "Save failed";
    }
    return "Progression error";
}

nlohmann::json& LocalProgressionManager::ensureMeta() {
    EnsureProgressionMetaShape(gLocalCache.meta);
    return gLocalCache.meta;
}

void LocalProgressionManager::load() {
    gLocalCache.load();
    ensureMeta();
}

const nlohmann::json& LocalProgressionManager::syncMeta() {
    return ensureMeta();
}

WeaponUnlockResult LocalProgressionManager::unlockWeapon(const std::string& weaponId) {
    auto& meta = ensureMeta();
    WeaponUnlockResult result{};
    result.ecRemaining = meta.value("ec", 0);
    const WeaponDef* weapon = FindWeaponByKey(weaponId);
    if (!weapon) {
        result.error = ProgressionError::UnknownWeapon;
        return result;
    }
    if (result.ecRemaining < weapon->unlockCost) {
        result.error = ProgressionError::InsufficientEC;
        return result;
    }
    for (const auto& unlocked : meta["unlocked_weapons"]) {
        if (unlocked.is_string() && unlocked.get<std::string>() == weaponId) {
            result.error = ProgressionError::AlreadyUnlocked;
            return result;
        }
    }
    result.ecRemaining -= weapon->unlockCost;
    result.ok = SaveMetaMutation([&](nlohmann::json& candidate) {
        candidate["unlocked_weapons"].push_back(weaponId);
        candidate["ec"] = result.ecRemaining;
    });
    if (!result.ok)
        result.error = ProgressionError::SaveFailed;
    return result;
}

UpgradeMutationResult LocalProgressionManager::purchaseUpgrade(const std::string& branch, int levels) {
    UpgradeMutationResult result{};
    const int branchIdx = FindBranchIndex(branch);
    if (branchIdx < 0) {
        result.error = ProgressionError::InvalidBranch;
        return result;
    }
    auto& meta = ensureMeta();
    result.ecTotal = meta.value("ec", 0);
    const int current = std::max(0, meta["tech_tree"]["branches"].value(branch, 0));
    result.newLevel = current;
    if (levels <= 0 || levels > kBranchDefs[branchIdx].maxLevel - current) {
        result.error = ProgressionError::ValidationFailed;
        return result;
    }
    const int cost = kBranchDefs[branchIdx].costPerLevel * levels;
    if (result.ecTotal < cost) {
        result.error = ProgressionError::InsufficientEC;
        return result;
    }
    result.ecTotal -= cost;
    result.newLevel += levels;
    result.ok = SaveMetaMutation([&](nlohmann::json& candidate) {
        candidate["ec"] = result.ecTotal;
        candidate["tech_tree"]["branches"][branch] = result.newLevel;
    });
    if (!result.ok)
        result.error = ProgressionError::SaveFailed;
    return result;
}

UpgradeMutationResult LocalProgressionManager::respec() {
    UpgradeMutationResult result{};
    auto& meta = ensureMeta();
    result.ecTotal = meta.value("ec", 0);
    const auto& branches = meta["tech_tree"]["branches"];
    std::int64_t totalRefund = 0;
    for (int i = 0; i < PlayerTechTree::kCount; ++i) {
        const char* key = MetaProgressionBranchKey(i);
        if (!key)
            continue;
        const int level = std::clamp(branches.value(key, 0), 0, kBranchDefs[i].maxLevel);
        totalRefund += static_cast<std::int64_t>(kBranchDefs[i].costPerLevel) * level;
    }
    totalRefund = totalRefund * 9 / 10;
    result.ecRefunded = static_cast<int>(std::min<std::int64_t>(totalRefund, std::numeric_limits<int>::max()));
    result.ecTotal = ClampProgressionEC(static_cast<std::int64_t>(result.ecTotal) + result.ecRefunded);
    result.ok = SaveMetaMutation([&](nlohmann::json& candidate) {
        for (int i = 0; i < PlayerTechTree::kCount; ++i) {
            if (const char* key = MetaProgressionBranchKey(i))
                candidate["tech_tree"]["branches"][key] = 0;
        }
        candidate["ec"] = result.ecTotal;
    });
    if (!result.ok)
        result.error = ProgressionError::SaveFailed;
    return result;
}
