#include "data/data_registry.hpp"
#include "data/json_utils.hpp"

#include <algorithm>
#include <iostream>

bool DataRegistry::loadUpgrades(const std::string& path) {
    nlohmann::json root;
    if (!ReadJsonFile(path, root, "DataRegistry"))
        return false;

    try {
        if (!root.contains("tuning") || !root["tuning"].is_object()) {
            std::cerr << "[DataRegistry] ERROR: '" << path << "' has no 'tuning' object\n";
            return false;
        }
        const auto& t = root["tuning"];

        upgrades_.allDamagePerStack = t.value("all_damage_per_stack", upgrades_.allDamagePerStack);
        upgrades_.xpPerStack = t.value("xp_per_stack", upgrades_.xpPerStack);
        upgrades_.dashDurationPerStack = t.value("dash_duration_per_stack", upgrades_.dashDurationPerStack);

        upgrades_.allCdrPerStack = t.value("all_cdr_per_stack", upgrades_.allCdrPerStack);
        upgrades_.allCdrFloor = t.value("all_cdr_floor", upgrades_.allCdrFloor);
        upgrades_.dashCdrPerStack = t.value("dash_cdr_per_stack", upgrades_.dashCdrPerStack);
        upgrades_.dashCdrFloor = t.value("dash_cdr_floor", upgrades_.dashCdrFloor);
        upgrades_.ghostFormPerStack = t.value("ghost_form_per_stack", upgrades_.ghostFormPerStack);
        upgrades_.ghostFormFloor = t.value("ghost_form_floor", upgrades_.ghostFormFloor);

        upgrades_.medDropBase = t.value("med_drop_base", upgrades_.medDropBase);

        upgrades_.rageCorePerStack = t.value("rage_core_per_stack", upgrades_.rageCorePerStack);
        upgrades_.rageCoreHpThreshold = t.value("rage_core_hp_threshold", upgrades_.rageCoreHpThreshold);
        upgrades_.weaponSynergyPerStack = t.value("weapon_synergy_per_stack", upgrades_.weaponSynergyPerStack);

        upgrades_.twinVolleyPerStack = t.value("twin_volley_per_stack", upgrades_.twinVolleyPerStack);
        upgrades_.twinVolleyCap = t.value("twin_volley_cap", upgrades_.twinVolleyCap);
        upgrades_.piercingPerStack = t.value("piercing_per_stack", upgrades_.piercingPerStack);
        upgrades_.piercingCap = t.value("piercing_cap", upgrades_.piercingCap);
        upgrades_.blastPerStack = t.value("blast_per_stack", upgrades_.blastPerStack);
        upgrades_.blastCap = t.value("blast_cap", upgrades_.blastCap);
        upgrades_.blastRadius = t.value("blast_radius", upgrades_.blastRadius);
        upgrades_.blastDamageMult = t.value("blast_damage_mult", upgrades_.blastDamageMult);
        upgrades_.pointBlankPerStack = t.value("point_blank_per_stack", upgrades_.pointBlankPerStack);
        upgrades_.pointBlankCap = t.value("point_blank_cap", upgrades_.pointBlankCap);
        upgrades_.pointBlankRange = t.value("point_blank_range", upgrades_.pointBlankRange);
        upgrades_.frostSlowPerStack = t.value("frost_slow_per_stack", upgrades_.frostSlowPerStack);
        upgrades_.frostFloor = t.value("frost_floor", upgrades_.frostFloor);
        upgrades_.frostSeconds = t.value("frost_seconds", upgrades_.frostSeconds);
        upgrades_.frostBossFactor = t.value("frost_boss_factor", upgrades_.frostBossFactor);

        upgrades_.shipVolleyBase = t.value("ship_volley_base", upgrades_.shipVolleyBase);
        upgrades_.shipPierceBase = t.value("ship_pierce_base", upgrades_.shipPierceBase);
        upgrades_.shipBlastBase = t.value("ship_blast_base", upgrades_.shipBlastBase);
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] ERROR: bad upgrade tuning in '" << path << "': " << e.what() << '\n';
        return false;
    }

    // Range guards. These values are multiplied into damage, cooldowns and the
    // player hitbox every frame, so out-of-range data has to be corrected here
    // rather than producing a zero cooldown or a negative hitbox later.
    auto clampFloor = [](float& v, const char* name) {
        if (v <= 0.f || v > 1.f) {
            std::cerr << "[DataRegistry] WARNING: " << name << '=' << v << " out of (0,1]; clamped\n";
            v = std::clamp(v, 0.01f, 1.f);
        }
    };
    clampFloor(upgrades_.allCdrFloor, "all_cdr_floor");
    clampFloor(upgrades_.dashCdrFloor, "dash_cdr_floor");
    clampFloor(upgrades_.ghostFormFloor, "ghost_form_floor");
    clampFloor(upgrades_.frostFloor, "frost_floor");

    auto clampNonNegative = [](float& v, const char* name) {
        if (v < 0.f) {
            std::cerr << "[DataRegistry] WARNING: " << name << '=' << v << " is negative; clamped to 0\n";
            v = 0.f;
        }
    };
    clampNonNegative(upgrades_.allDamagePerStack, "all_damage_per_stack");
    clampNonNegative(upgrades_.xpPerStack, "xp_per_stack");
    clampNonNegative(upgrades_.dashDurationPerStack, "dash_duration_per_stack");
    clampNonNegative(upgrades_.allCdrPerStack, "all_cdr_per_stack");
    clampNonNegative(upgrades_.dashCdrPerStack, "dash_cdr_per_stack");
    clampNonNegative(upgrades_.ghostFormPerStack, "ghost_form_per_stack");
    clampNonNegative(upgrades_.rageCorePerStack, "rage_core_per_stack");
    clampNonNegative(upgrades_.weaponSynergyPerStack, "weapon_synergy_per_stack");
    clampNonNegative(upgrades_.twinVolleyPerStack, "twin_volley_per_stack");
    clampNonNegative(upgrades_.piercingPerStack, "piercing_per_stack");
    clampNonNegative(upgrades_.blastPerStack, "blast_per_stack");
    clampNonNegative(upgrades_.blastRadius, "blast_radius");
    clampNonNegative(upgrades_.blastDamageMult, "blast_damage_mult");
    clampNonNegative(upgrades_.pointBlankPerStack, "point_blank_per_stack");
    clampNonNegative(upgrades_.pointBlankRange, "point_blank_range");
    clampNonNegative(upgrades_.frostSlowPerStack, "frost_slow_per_stack");
    clampNonNegative(upgrades_.frostSeconds, "frost_seconds");
    clampNonNegative(upgrades_.shipVolleyBase, "ship_volley_base");
    clampNonNegative(upgrades_.shipPierceBase, "ship_pierce_base");
    clampNonNegative(upgrades_.shipBlastBase, "ship_blast_base");

    // med_drop_base is a divisor exponent; <= 1 would turn the upgrade into a
    // penalty and exactly 0 would divide by zero.
    if (upgrades_.medDropBase <= 1.f) {
        std::cerr << "[DataRegistry] WARNING: med_drop_base=" << upgrades_.medDropBase
                  << " must exceed 1; reset to 1.1\n";
        upgrades_.medDropBase = 1.1f;
    }

    // A threshold outside [0,1] makes RageCore either never or always active.
    if (upgrades_.rageCoreHpThreshold < 0.f || upgrades_.rageCoreHpThreshold > 1.f) {
        std::cerr << "[DataRegistry] WARNING: rage_core_hp_threshold=" << upgrades_.rageCoreHpThreshold
                  << " outside [0,1]; clamped\n";
        upgrades_.rageCoreHpThreshold = std::clamp(upgrades_.rageCoreHpThreshold, 0.f, 1.f);
    }

    std::cout << "[DataRegistry] Loaded upgrade tuning from " << path << '\n';
    return true;
}
