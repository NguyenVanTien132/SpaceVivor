#include "data/data_registry.hpp"
#include "data/json_utils.hpp"

#include <algorithm>
#include <iostream>

bool DataRegistry::loadBulletEffects(const std::string& path) {
    nlohmann::json root;
    if (!ReadOptionalJsonFile(path, root, "DataRegistry"))
        return false;
    try {
        auto& d = bulletEffectDefaults_;
        auto loadSec = [&](const char* key, auto fn) {
            if (root.contains(key) && root[key].is_object())
                fn(root[key]);
        };
        loadSec("aoe", [&](const auto& j) {
            d.aoeRadius = j.value("radius", d.aoeRadius);
            d.aoeDamageMult = j.value("damage_mult", d.aoeDamageMult);
        });
        loadSec("decoy",
                [&](const auto& j) { d.decoyAttractRadius = j.value("attract_radius", d.decoyAttractRadius); });
        loadSec("critical_hit", [&](const auto& j) {
            d.critChance = j.value("chance", d.critChance);
            d.critMultiplier = j.value("multiplier", d.critMultiplier);
        });
        loadSec("ricochet", [&](const auto& j) {
            d.ricochetBlastDamageFraction = j.value("blast_damage_fraction", d.ricochetBlastDamageFraction);
        });
        loadSec("black_hole", [&](const auto& j) {
            d.blackHoleGrowthSeconds = j.value("growth_seconds", d.blackHoleGrowthSeconds);
            d.blackHoleWarningSeconds = j.value("warning_seconds", d.blackHoleWarningSeconds);
            d.blackHoleInitialRadius = j.value("initial_radius", d.blackHoleInitialRadius);
            d.blackHoleMaxRadius = j.value("max_radius", d.blackHoleMaxRadius);
            d.blackHoleBlastRadius = j.value("blast_radius", d.blackHoleBlastRadius);
            d.blackHoleAcceleration = j.value("acceleration", d.blackHoleAcceleration);
            d.blackHoleBossPullFactor = j.value("boss_pull_factor", d.blackHoleBossPullFactor);
            d.blackHoleBossPullFactor = std::clamp(d.blackHoleBossPullFactor, 0.f, 1.f);
            d.blackHoleInitialRadius = std::max(10.f, d.blackHoleInitialRadius);
            d.blackHoleMaxRadius = std::max(d.blackHoleInitialRadius, d.blackHoleMaxRadius);
        });
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad bullet_effects field: " << e.what() << '\n';
        return false;
    }
    std::cout << "[DataRegistry] Loaded bullet effect defaults from " << path << '\n';
    return true;
}
