#include "render/ui_textures.hpp"
#include "render/sprite_renderer.hpp"
#include "components/upgrades.hpp"   // kUpgradeCount
#include "progression/tech_tree.hpp" // TechBranch::COUNT for branch icons
#include "data/weapon_data.hpp"      // weapon id convention

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <nlohmann/json.hpp>

namespace {

const char* kWeaponIconIds[] = {
    "short_gun_normal", "scatter_gun_normal",  "piercing_gun_normal", "bomb_gun_normal",
    "seed_gun_normal",  "ricochet_gun_normal", "",                    "blackhole_gun_normal",
};
const char* kWeaponUiIconIds[] = {
    "weapon_short_gun", "weapon_scatter_gun",  "weapon_piercing_gun", "weapon_bomb_gun",
    "weapon_seed_gun",  "weapon_ricochet_gun", "weapon_decoy_gun",    "weapon_blackhole_gun",
};
const char* kUpgradeIconIds[] = {
    "upgrade_rage_core",    "upgrade_weapon_synergy", "upgrade_xp_amplifier", "upgrade_med_drop",
    "upgrade_dash_cdr",     "upgrade_dash_duration",  "upgrade_compact_hull", "upgrade_all_dmg",
    "upgrade_all_cdr",      "upgrade_revive",         "upgrade_twin_volley",  "upgrade_piercing_rounds",
    "upgrade_blast_rounds", "upgrade_point_blank",    "upgrade_frost_rounds",
};
const char* kBranchIconIds[] = {
    "upgrade_all_dmg", "upgrade_all_cdr",   "branch_magnet_radius", "branch_ec_bonus",
    "branch_max_hp",   "branch_move_speed", "branch_crit_chance",   "branch_crit_damage",
};
constexpr int kBranchCount = static_cast<int>(TechBranch::COUNT);
constexpr int kWeaponIconCount = static_cast<int>(std::size(kWeaponIconIds));
constexpr int kUpgradeFirstStep = kWeaponIconCount;
constexpr int kBranchFirstStep = kUpgradeFirstStep + kUpgradeCount;
constexpr int kLoadStepCount = kBranchFirstStep + kBranchCount;
static_assert(std::size(kWeaponIconIds) == kWeaponIconCount, "Weapon icon contract must cover every base slot");
static_assert(std::size(kWeaponUiIconIds) == kWeaponIconCount, "Dedicated weapon icon ids must cover every base slot");
static_assert(std::size(kUpgradeIconIds) == kUpgradeCount, "Upgrade icon contract must cover every UpgradeID");
static_assert(std::size(kBranchIconIds) == kBranchCount, "Branch icon contract must cover every TechBranch");

std::array<Texture2D, kWeaponIconCount> gWeaponIcons{};
std::array<Texture2D, kUpgradeCount> gUpgradeIcons{};
std::array<Texture2D, kBranchCount> gBranchIcons{};
// Slots borrow handles owned by this cache, including shared tech-tree icons.
std::unordered_map<std::string, Texture2D> gTextureCache;
std::array<std::string, kWeaponIconCount> gWeaponIconPaths{};
std::array<std::string, kUpgradeCount> gUpgradeIconPaths{};
std::array<std::string, kBranchCount> gBranchIconPaths{};
bool gContractsLoaded = false;
bool gContractsValid = true;

bool LoadUIContracts() {
    if (gContractsLoaded)
        return gContractsValid;
    gContractsLoaded = true;
    constexpr const char* kManifestPath = "assets/art/manifest.json";
    try {
        if (!FileExists(kManifestPath))
            throw std::runtime_error("required art manifest is missing: assets/art/manifest.json");
        std::ifstream input(kManifestPath);
        if (!input)
            throw std::runtime_error("cannot open required art manifest");
        nlohmann::json manifest;
        input >> manifest;
        if (!manifest.is_object() || manifest.value("family", std::string{}) != "spacevivor-art" ||
            !manifest.contains("sprites") || !manifest.at("sprites").is_array() ||
            !manifest.contains("ui_icon_contract") || !manifest.contains("weapon_icon_contract"))
            throw std::runtime_error("Art manifest is missing required UI contracts");

        std::unordered_map<std::string, nlohmann::json> records;
        for (const auto& entry : manifest.at("sprites")) {
            if (!entry.is_object() || !entry.contains("id") || !entry.at("id").is_string())
                throw std::runtime_error("Art catalog contains a record without a string id");
            if (!records.emplace(entry.at("id").get<std::string>(), entry).second)
                throw std::runtime_error("duplicate prepared UI sprite id in catalog");
        }
        const auto requireRole = [&](const std::string& id, const std::string& expectedRole) -> const nlohmann::json& {
            const auto found = records.find(id);
            if (found == records.end())
                throw std::runtime_error("missing prepared UI icon: " + id);
            const auto& semantics = found->second.value("semantics", nlohmann::json::object());
            if (!semantics.is_object() || semantics.value("role", std::string{}) != expectedRole)
                throw std::runtime_error("prepared UI record has the wrong semantic role: " + id + " (expected " +
                                         expectedRole + ")");
            return found->second;
        };
        const auto pathFor = [&](const std::string& id, const std::string& expectedRole) -> std::string {
            const auto& record = requireRole(id, expectedRole);
            if (!record.contains("prepared") || !record.at("prepared").is_string())
                throw std::runtime_error("prepared UI record has no raster path: " + id);
            const std::string path = record.at("prepared").get<std::string>();
            if (path.rfind("assets/art/", 0) != 0 || !FileExists(path.c_str()))
                throw std::runtime_error("prepared UI icon path is missing or outside assets/art: " + path);
            return path;
        };
        const auto requireOrder = [&](const nlohmann::json& order, const char* const* expected, size_t count,
                                      const char* label) {
            if (!order.is_array() || order.size() != count)
                throw std::runtime_error(std::string("invalid art UI ") + label + " order length");
            for (size_t i = 0; i < count; ++i)
                if (!order.at(i).is_string() || order.at(i).get<std::string>() != expected[i])
                    throw std::runtime_error(std::string("Art UI ") + label + " order differs from runtime enum order");
        };
        const auto requireUiRecord = [&](const std::string& id, const char* collection, int index,
                                         const char* role) -> std::string {
            const auto& record = requireRole(id, role);
            const auto& semantics = record.at("semantics");
            if (semantics.value("ui_collection", std::string{}) != collection ||
                semantics.value("ui_index", -1) != index)
                throw std::runtime_error("UI icon semantic index does not match its runtime slot: " + id);
            return pathFor(id, role);
        };

        const auto& uiContract = manifest.at("ui_icon_contract");
        requireOrder(uiContract.at("upgrade_lookup_order"), kUpgradeIconIds, kUpgradeCount, "upgrade");
        requireOrder(uiContract.at("branch_lookup_order"), kBranchIconIds, kBranchCount, "branch");
        requireOrder(uiContract.at("weapon_lookup_order"), kWeaponUiIconIds, kWeaponIconCount, "weapon");
        const auto& aliases = uiContract.at("branch_aliases");
        if (aliases.value("branch_0", std::string{}) != "upgrade_all_dmg" ||
            aliases.value("branch_1", std::string{}) != "upgrade_all_cdr")
            throw std::runtime_error("branch icon aliases do not match TechBranch 0/1");
        for (int i = 0; i < kUpgradeCount; ++i)
            gUpgradeIconPaths[i] = requireUiRecord(kUpgradeIconIds[i], "upgrade", i, "ui_upgrade_icon");
        gBranchIconPaths[0] = pathFor(kBranchIconIds[0], "ui_upgrade_icon");
        gBranchIconPaths[1] = pathFor(kBranchIconIds[1], "ui_upgrade_icon");
        for (int i = 2; i < kBranchCount; ++i)
            gBranchIconPaths[i] = requireUiRecord(kBranchIconIds[i], "branch", i, "ui_branch_icon");

        const auto& weaponContract = manifest.at("weapon_icon_contract");
        const auto& weaponOrder = weaponContract.at("lookup_order");
        if (!weaponOrder.is_array() || weaponOrder.size() != kWeaponIconCount ||
            !weaponContract.value("ultimate_slots_reuse_icon_asset", false) ||
            weaponContract.value("ultimate_slots_reuse_base_icon", false))
            throw std::runtime_error(
                "Art weapon icon contract must define dedicated icons and explicit ultimate reuse");
        for (int i = 0; i < kWeaponIconCount; ++i) {
            const auto& slot = weaponOrder.at(i);
            if (slot.at("slot_index").get<int>() != i || slot.at("weapon_id").get<int>() != i ||
                slot.at("ultimate_weapon_id").get<int>() != i + kUltimateIdOffset ||
                slot.value("projectile_asset_id", std::string{}) != kWeaponIconIds[i] ||
                slot.value("icon_asset_id", std::string{}) != kWeaponUiIconIds[i] || slot.contains("base_asset_id"))
                throw std::runtime_error("weapon icon mapping does not match runtime weapon/ultimate slots");
            // The decoy has no projectile art: its hardware is the deployed beacon.
            if (kWeaponIconIds[i][0]) {
                const auto& projectile = requireRole(kWeaponIconIds[i], "friendly_projectile");
                const auto& projectileSemantics = projectile.at("semantics");
                if (projectileSemantics.value("projectile_stage", std::string{}) != "normal" ||
                    projectileSemantics.value("weapon_id", -1) != i)
                    throw std::runtime_error("weapon icon projectile reference has mismatched role semantics");
                (void)pathFor(kWeaponIconIds[i], "friendly_projectile");
            }
            const auto& icon = requireRole(kWeaponUiIconIds[i], "ui_weapon_icon");
            const auto& iconSemantics = icon.at("semantics");
            if (iconSemantics.value("ui_collection", std::string{}) != "weapon" ||
                iconSemantics.value("ui_index", -1) != i || iconSemantics.value("weapon_id", -1) != i ||
                iconSemantics.value("ultimate_weapon_id", -1) != i + kUltimateIdOffset ||
                !iconSemantics.value("ultimate_slots_reuse_icon_asset", false))
                throw std::runtime_error("dedicated weapon icon semantics do not match runtime slots: " +
                                         std::string(kWeaponUiIconIds[i]));
            gWeaponIconPaths[i] = pathFor(kWeaponUiIconIds[i], "ui_weapon_icon");
        }
    } catch (const std::exception& error) {
        gContractsValid = false;
        gWeaponIconPaths.fill({});
        gUpgradeIconPaths.fill({});
        gBranchIconPaths.fill({});
        std::cerr << "[UITextures] Invalid art UI asset contract: " << error.what() << "\n";
    }
    return gContractsValid;
}

// Load an optional texture: missing file is fine (returns {}), no error spam.
Texture2D LoadOptional(const char* path) {
    const auto cached = gTextureCache.find(path);
    if (cached != gTextureCache.end())
        return cached->second;
    if (!FileExists(path))
        return {};
    Texture2D t = LoadTexture(path);
    if (t.id != 0) {
        SetTextureFilter(t, TEXTURE_FILTER_POINT);
        gTextureCache.emplace(path, t);
    }
    if (t.id != 0)
        std::cout << "[UITextures] Loaded " << path << "\n";
    return t;
}

} // namespace

int GetUITextureLoadStepCount() {
    return kLoadStepCount;
}

bool LoadUITextureStep(int step) {
    if (step < 0 || step >= kLoadStepCount)
        return false;
    if (!LoadUIContracts())
        return false;
    if (step < kUpgradeFirstStep) {
        const std::string& authored = gWeaponIconPaths[step];
        if (authored.empty()) {
            std::cerr << "[UITextures] ERROR: missing required art weapon icon slot " << step << "\n";
            return false;
        }
        gWeaponIcons[step] = LoadOptional(authored.c_str());
        return gWeaponIcons[step].id != 0;
    } else if (step < kBranchFirstStep) {
        int idx = step - kUpgradeFirstStep;
        const std::string& authored = gUpgradeIconPaths[idx];
        if (authored.empty()) {
            std::cerr << "[UITextures] ERROR: missing required art upgrade icon slot " << idx << "\n";
            return false;
        }
        gUpgradeIcons[idx] = LoadOptional(authored.c_str());
        return gUpgradeIcons[idx].id != 0;
    } else {
        const int idx = step - kBranchFirstStep;
        const std::string& authored = gBranchIconPaths[idx];
        if (authored.empty()) {
            std::cerr << "[UITextures] ERROR: missing required art branch icon slot " << idx << "\n";
            return false;
        }
        gBranchIcons[idx] = LoadOptional(authored.c_str());
        return gBranchIcons[idx].id != 0;
    }
}

void UnloadUITextures() {
    for (const auto& entry : gTextureCache)
        UnloadTexture(entry.second);
    gTextureCache.clear();
    gWeaponIcons.fill({});
    gUpgradeIcons.fill({});
    gBranchIcons.fill({});
    gWeaponIconPaths.fill({});
    gUpgradeIconPaths.fill({});
    gBranchIconPaths.fill({});
    gContractsLoaded = false;
    gContractsValid = true;
}

Texture2D GetWeaponIcon(int weaponDefId) {
    int base = weaponDefId;
    if (IsUltimateWeaponId(base))
        base -= kUltimateIdOffset; // ultimate reuses base icon
    if (base < 0 || base >= kWeaponIconCount)
        return {};
    return gWeaponIcons[base];
}

Texture2D GetUpgradeIcon(int upgradeId) {
    if (upgradeId < 0 || upgradeId >= kUpgradeCount)
        return {};
    return gUpgradeIcons[upgradeId];
}

Rectangle UiIconFrame(Texture2D icon, double timeSeconds) {
    const int side = std::max(1, icon.height);
    const int frames = std::max(1, icon.width / side);
    const int frame = timeSeconds < 0 ? 0 : static_cast<int>(timeSeconds * 8.0) % frames;
    return {static_cast<float>(frame * side), 0.f, static_cast<float>(side), static_cast<float>(side)};
}

Texture2D GetBranchIcon(int branchIndex) {
    if (branchIndex < 0 || branchIndex >= kBranchCount)
        return {};
    return gBranchIcons[branchIndex];
}
