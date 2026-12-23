#include "data/data_registry.hpp"
#include "data/json_utils.hpp"
#include "nlohmann/json.hpp"

#include <iostream>

bool DataRegistry::loadWeapons(const std::string& path) {
    nlohmann::json root;
    if (!ReadJsonFile(path, root, "DataRegistry")) {
        return false;
    }

    if (!root.contains("weapons") || !root["weapons"].is_array()) {
        std::cerr << "[DataRegistry] ERROR: 'weapons' array missing in " << path << '\n';
        return false;
    }

    bool enumsValid = true;
    // Targeting string to enum.
    auto parseTargeting = [&enumsValid](const std::string& s) -> TargetingType {
        if (s == "random")
            return TargetingType::Random;
        if (s == "line_max")
            return TargetingType::LineMax;
        if (s == "line_max_boss")
            return TargetingType::LineMaxBossFirst;
        if (s == "reverse_dir")
            return TargetingType::ReverseDir;
        if (s != "nearest") {
            std::cerr << "[DataRegistry] WARNING: unknown targeting '" << s << "', defaulting to Nearest\n";
            enumsValid = false;
        }
        return TargetingType::Nearest;
    };

    constexpr float kDegToRad = 3.14159265f / 180.f;

    // Build into a fresh container and preserve JSON order for deterministic
    // menus and drop candidate ordering.
    std::vector<WeaponDef> next;
    bool valid = true;
    for (const auto& j : root["weapons"]) {
        // .value()/.get<float>() throw type_error on a wrong-type field;
        // catch per record so one malformed weapon is skipped, not fatal.
        try {
            WeaponDef d;
            d.id = j.value("id", d.id);
            d.key = j.value("key", std::string());
            d.name = j.value("name", d.name);
            if (d.key.empty())
                d.key = d.name;
            d.targeting = parseTargeting(j.value("targeting", std::string("nearest")));
            d.damage = j.value("damage", d.damage);
            d.projectileGroup = j.value("projectile_group", d.projectileGroup);
            d.cooldown = j.value("cooldown", d.cooldown);
            d.bulletSpeed = j.value("bullet_speed", d.bulletSpeed);
            d.bulletLifetime = j.value("bullet_lifetime", d.bulletLifetime);
            d.bulletSize = j.value("bullet_size", d.bulletSize);
            d.bulletCount = j.value("bullet_count", d.bulletCount);
            // Accept spread in degrees for readability, convert to radians
            float spreadDeg = j.value("spread_angle_deg", 0.f);
            d.spreadAngle = spreadDeg * kDegToRad;
            // Bullet effects: optional "effects" array.
            if (j.contains("effects") && j["effects"].is_array()) {
                auto parseEffectType = [&enumsValid](const std::string& s) -> BulletEffectType {
                    if (s == "pierce")
                        return BulletEffectType::Pierce;
                    if (s == "ricochet")
                        return BulletEffectType::Ricochet;
                    if (s == "aoe")
                        return BulletEffectType::AOE;
                    if (s == "decoy")
                        return BulletEffectType::Decoy;
                    if (s == "critical_hit")
                        return BulletEffectType::CriticalHit;
                    if (s == "black_hole")
                        return BulletEffectType::BlackHole;
                    std::cerr << "[DataRegistry] WARNING: unknown bullet effect type '" << s
                              << "', defaulting to Pierce\n";
                    enumsValid = false;
                    return BulletEffectType::Pierce; // fallback
                };
                for (const auto& ej : j["effects"]) {
                    if (!ej.contains("type") || !ej["type"].is_string())
                        continue;
                    EffectDef ed;
                    ed.type = parseEffectType(ej["type"].get<std::string>());
                    ed.p1 = ej.value("p1", 0.f);
                    ed.p2 = ej.value("p2", 0.f);
                    ed.p3 = ej.value("p3", 0.f);
                    d.effects.push_back(ed);
                }
            }
            // Ultimate linking + fire-level effects.
            d.ultimateDefId = j.value("ultimate_def_id", d.ultimateDefId);
            d.extraShotChance = j.value("extra_shot_chance", d.extraShotChance);
            d.extraShotCount = j.value("extra_shot_count", d.extraShotCount);
            // Rarity + unlock cost.
            auto parseRarity = [&enumsValid](const std::string& s) -> WeaponRarity {
                if (s == "rare")
                    return WeaponRarity::Rare;
                if (s == "epic")
                    return WeaponRarity::Epic;
                if (s != "common") {
                    std::cerr << "[DataRegistry] WARNING: unknown rarity '" << s << "', defaulting to Common\n";
                    enumsValid = false;
                }
                return WeaponRarity::Common;
            };
            d.rarity = parseRarity(j.value("rarity", std::string("common")));
            d.unlockCost = j.value("unlock_cost", d.unlockCost);
            d.onKillShotChance = j.value("on_kill_shot_chance", 0.f);
            d.onKillOnly = j.value("on_kill_only", false);
            d.acceptsBulletMods = j.value("accepts_bullet_mods", true);
            // cooldown is the fire-rate denominator; a 0 value would cause
            // infinite-fire / div-by-zero. Clamp to a small positive min.
            if (d.cooldown < 1e-4f)
                d.cooldown = 1e-4f;
            next.push_back(std::move(d));
        } catch (const std::exception& e) {
            std::cerr << "[DataRegistry] WARNING: bad weapon record skipped: " << e.what() << '\n';
            valid = false;
        }
    }

    weapons_ = std::move(next);

    std::cout << "[DataRegistry] Loaded " << weapons_.size() << " weapon definitions from " << path << '\n';
    return valid && enumsValid;
}
