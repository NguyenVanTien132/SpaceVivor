#include "progression/progression_json.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace {
int SafeJsonIntValue(const nlohmann::json& value, int fallback) {
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        return number > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ? std::numeric_limits<int>::max()
                                                                                    : static_cast<int>(number);
    }
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        return static_cast<int>(
            std::clamp<std::int64_t>(number, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
    }
    return fallback;
}

int SafeJsonInt(const nlohmann::json& obj, const char* key, int fallback) {
    if (!obj.is_object())
        return fallback;
    const auto found = obj.find(key);
    return found == obj.end() ? fallback : SafeJsonIntValue(*found, fallback);
}

void RemoveRetiredUpgradeData(nlohmann::json& techTree) {
    techTree.erase("reroll_stock");
    techTree.erase("banish_stock");
    if (techTree.contains("branches") && techTree["branches"].is_object()) {
        techTree["branches"].erase("rerolls");
        techTree["branches"].erase("banishes");
    }
}
} // namespace

int ClampProgressionEC(std::int64_t value) {
    return static_cast<int>(std::clamp<std::int64_t>(value, 0, kMaxProgressionEC));
}

void EnsureProgressionMetaShape(nlohmann::json& meta) {
    if (!meta.is_object())
        meta = nlohmann::json::object();
    // Validate type, not just presence: a hand-edited profile with e.g. "ec" as a
    // string would otherwise reach meta.value("ec", 0) and throw type_error.
    meta["ec"] = ClampProgressionEC(SafeJsonInt(meta, "ec", 0));
    if (!meta.contains("stats") || !meta["stats"].is_object())
        meta["stats"] = nlohmann::json::object();
    if (!meta.contains("unlocked_weapons") || !meta["unlocked_weapons"].is_array())
        meta["unlocked_weapons"] = nlohmann::json::array();
    else {
        nlohmann::json weaponKeys = nlohmann::json::array();
        for (const auto& weapon : meta["unlocked_weapons"])
            if (weapon.is_string())
                weaponKeys.push_back(weapon);
        meta["unlocked_weapons"] = std::move(weaponKeys);
    }
    if (!meta.contains("tech_tree") || !meta["tech_tree"].is_object())
        meta["tech_tree"] = nlohmann::json::object();
    if (!meta["tech_tree"].contains("branches") || !meta["tech_tree"]["branches"].is_object())
        meta["tech_tree"]["branches"] = nlohmann::json::object();
    // Coerce every branch value to an integer so the .value<int>() reads in the
    // purchase/sell/respec paths cannot throw on a malformed value.
    for (auto& branch : meta["tech_tree"]["branches"])
        branch = std::max(0, SafeJsonIntValue(branch, 0));
    meta["stats"]["best_score"] = std::max(0, SafeJsonInt(meta["stats"], "best_score", 0));
    RemoveRetiredUpgradeData(meta["tech_tree"]);
}

nlohmann::json BuildMetaJsonFromProfile(const nlohmann::json& profile) {
    nlohmann::json meta = nlohmann::json::object();
    meta["ec"] = ClampProgressionEC(SafeJsonInt(profile, "ec", 0));
    const bool hasStats = profile.contains("stats") && profile["stats"].is_object();
    int bestScore = hasStats ? SafeJsonInt(profile["stats"], "best_score", 0)
                             : SafeJsonInt(profile, "best_score", SafeJsonInt(profile, "bestScore", 0));
    meta["stats"] = {
        {"best_score", bestScore},
    };

    nlohmann::json branches = nlohmann::json::object();
    if (profile.contains("tech_tree") && profile["tech_tree"].is_object()) {
        const auto& tree = profile["tech_tree"];
        if (tree.contains("branches") && tree["branches"].is_object())
            branches = tree["branches"];
        else
            branches = tree;
    } else if (profile.contains("techTree") && profile["techTree"].is_object()) {
        branches = profile["techTree"];
    }

    meta["tech_tree"] = {
        {"branches", branches},
    };
    if (profile.contains("unlocked_weapons") && profile["unlocked_weapons"].is_array())
        meta["unlocked_weapons"] = profile["unlocked_weapons"];
    else if (profile.contains("unlockedWeapons") && profile["unlockedWeapons"].is_array())
        meta["unlocked_weapons"] = profile["unlockedWeapons"];
    else
        meta["unlocked_weapons"] = nlohmann::json::array();
    EnsureProgressionMetaShape(meta);
    return meta;
}

nlohmann::json BuildProfileJsonFromMeta(const nlohmann::json& metaJson, const nlohmann::json& baseProfile) {
    nlohmann::json meta = metaJson;
    EnsureProgressionMetaShape(meta);
    nlohmann::json profile = baseProfile.is_object() ? baseProfile : nlohmann::json::object();

    profile.erase("bestScore");
    profile.erase("best_score");
    profile.erase("techTree");
    profile.erase("unlockedWeapons");
    nlohmann::json stats =
        profile.contains("stats") && profile["stats"].is_object() ? profile["stats"] : nlohmann::json::object();
    stats["best_score"] = meta["stats"]["best_score"];
    nlohmann::json techTree = profile.contains("tech_tree") && profile["tech_tree"].is_object()
                                  ? profile["tech_tree"]
                                  : nlohmann::json::object();
    techTree["branches"] = meta["tech_tree"]["branches"];

    profile["ec"] = meta["ec"];
    profile["stats"] = std::move(stats);
    profile["tech_tree"] = std::move(techTree);
    profile["unlocked_weapons"] = meta["unlocked_weapons"];
    return profile;
}
