#pragma once

#include "components/meta_progression.hpp"
#include "nlohmann/json.hpp"

// JSON branch keys for the meta-progression tech tree.
// NOTE: "ec_gain" is the key for ECBonus branch (NOT "ECBonus" — matches progression_service serialization).
inline constexpr const char* kMetaProgressionBranchKeys[PlayerTechTree::kCount] = {
    "all_damage", "all_cdr", "magnet_radius", "ec_gain", "base_hp", "move_speed", "crit_chance", "crit_damage"};

inline const char* MetaProgressionBranchKey(int index) {
    if (index < 0 || index >= PlayerTechTree::kCount)
        return nullptr;
    return kMetaProgressionBranchKeys[index];
}

inline nlohmann::json BuildMetaProgressionJson(const MetaProgressionData& meta) {
    nlohmann::json branches = nlohmann::json::object();
    for (int i = 0; i < PlayerTechTree::kCount; ++i) {
        const char* key = MetaProgressionBranchKey(i);
        if (key)
            branches[key] = meta.tree.levels[i];
    }

    return nlohmann::json{
        {"ec", meta.ec},
        {"unlocked_weapons", meta.unlockedWeapons},
        {"stats",
         {
             {"best_score", meta.bestScore},
         }},
        {"tech_tree",
         {
             {"branches", branches},
         }},
    };
}

inline void ApplyMetaProgressionJson(const nlohmann::json& data, MetaProgressionData& meta) {
    meta.ec = data.contains("ec") ? data.value("ec", 0) : data.value("energy_crystals", 0);
    meta.bestScore = 0;
    meta.unlockedWeapons.clear();
    for (int& level : meta.tree.levels)
        level = 0;

    if (data.contains("unlocked_weapons") && data["unlocked_weapons"].is_array()) {
        for (const auto& weapon : data["unlocked_weapons"]) {
            if (weapon.is_string())
                meta.unlockedWeapons.push_back(weapon.get<std::string>());
        }
    }

    const bool hasStatsObject = data.contains("stats") && data["stats"].is_object();
    const auto& stats = hasStatsObject ? data["stats"] : nlohmann::json::object();
    meta.bestScore =
        hasStatsObject ? stats.value("best_score", data.value("best_score", 0)) : data.value("best_score", 0);

    if (data.contains("tech_tree")) {
        const auto& techTree = data["tech_tree"];
        if (techTree.is_object() && techTree.contains("branches") && techTree["branches"].is_object()) {
            const auto& branches = techTree["branches"];
            for (int i = 0; i < PlayerTechTree::kCount; ++i) {
                const char* key = MetaProgressionBranchKey(i);
                if (key)
                    meta.tree.levels[i] = branches.value(key, 0);
            }
        }
    }
}
