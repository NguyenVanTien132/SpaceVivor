#include "data/data_registry.hpp"
#include "data/json_utils.hpp"

#include <algorithm>
#include <iostream>
#include <cmath>
#include <stdexcept>

bool DataRegistry::loadBalanceConfig(const std::string& path) {
    nlohmann::json root;
    if (!ReadJsonFile(path, root, "DataRegistry"))
        return false;
    bool valid = true;

    // Player
    if (root.contains("player") && root["player"].is_object()) {
        const auto& p = root["player"];
        try { // a wrong-type field throws type_error; keep prior values on failure
            player_.hp = p.value("hp", player_.hp);
            player_.speed = p.value("speed", player_.speed);
            player_.hitboxRadius = p.value("hitbox_radius", player_.hitboxRadius);
            player_.visualSize = p.value("visual_size", player_.visualSize);
            player_.pickupCollectionRadius = p.value("pickup_collection_radius", player_.pickupCollectionRadius);
            player_.gemCollectionRadius = p.value("gem_collection_radius", player_.gemCollectionRadius);
            player_.magnetRadius = p.value("magnet_radius", player_.magnetRadius);
            player_.dashSpeed = p.value("dash_speed", player_.dashSpeed);
            player_.dashDuration = p.value("dash_duration", player_.dashDuration);
            player_.dashCooldown = p.value("dash_cooldown", player_.dashCooldown);
            player_.iframeDuration = p.value("iframe_duration", player_.iframeDuration);
            player_.dashBufferWindow = p.value("dash_buffer_window", player_.dashBufferWindow);
            player_.acceleration = p.value("acceleration", player_.acceleration);
            player_.drag = p.value("drag", player_.drag);
            player_.hudTimeout = p.value("hud_timeout", player_.hudTimeout);
            player_.hudDelay = p.value("hud_delay", player_.hudDelay);
            player_.hudPickupSuppressDuration =
                p.value("hud_pickup_suppress_duration", player_.hudPickupSuppressDuration);
            player_.weaponDropCount = p.value("weapon_drop_count", player_.weaponDropCount);
            player_.weaponOwnedOfferBias = p.value("weapon_owned_offer_bias", player_.weaponOwnedOfferBias);
            if (p.contains("weapon_rarity_weights") && p["weapon_rarity_weights"].is_object()) {
                const auto& weights = p["weapon_rarity_weights"];
                player_.weaponRarityWeights[0] = std::max(0.f, weights.value("common", player_.weaponRarityWeights[0]));
                player_.weaponRarityWeights[1] = std::max(0.f, weights.value("rare", player_.weaponRarityWeights[1]));
                player_.weaponRarityWeights[2] = std::max(0.f, weights.value("epic", player_.weaponRarityWeights[2]));
            }
            player_.weaponPickupLifetime = p.value("weapon_pickup_lifetime", player_.weaponPickupLifetime);
            player_.weaponSpawnMargin = p.value("weapon_spawn_margin", player_.weaponSpawnMargin);
            player_.reviveHpRestore = p.value("revive_hp_restore", player_.reviveHpRestore);
            player_.reviveIframeDuration = p.value("revive_iframe_duration", player_.reviveIframeDuration);
            player_.inputDeadzoneThreshold = p.value("input_deadzone_threshold", player_.inputDeadzoneThreshold);
            player_.dashSteerDeadzoneThreshold =
                p.value("dash_steer_deadzone_threshold", player_.dashSteerDeadzoneThreshold);
            player_.levelXpBase = p.value("level_xp_base", player_.levelXpBase);
            player_.levelXpExponent = p.value("level_xp_exponent", player_.levelXpExponent);
            player_.hudSuppressRadius = p.value("hud_suppress_radius", player_.hudSuppressRadius);
            player_.hudResumeDelay = p.value("hud_resume_delay", player_.hudResumeDelay);
        } catch (const std::exception& e) {
            std::cerr << "[DataRegistry] WARNING: bad 'player' field: " << e.what() << '\n';
            valid = false;
        }
        // clamp denominators / used-as-divisor values to a small positive min
        // so a 0 value can't cause div-by-zero or an infinite-fire loop.
        if (player_.dashDuration < 1e-4f)
            player_.dashDuration = 1e-4f;
    } else {
        std::cerr << "[DataRegistry] WARNING: 'player' section missing in " << path << '\n';
        valid = false;
    }

    // Gem tiers
    if (root.contains("gem_tiers") && root["gem_tiers"].is_array()) {
        for (const auto& g : root["gem_tiers"]) {
            try { // per-record guard against type_error
                int tier = g.value("tier", 0);
                if (tier < 1 || tier > 3) {
                    std::cerr << "[DataRegistry] WARNING: invalid gem tier " << tier << " in " << path << '\n';
                    valid = false;
                    continue;
                }
                GemTierData& td = gemTiers_[tier - 1];
                td.tier = tier;
                td.experience = g.value("experience", td.experience);
                td.lifetime = g.value("lifetime", td.lifetime);
                td.hitboxRadius = g.value("hitbox_radius", td.hitboxRadius);
            } catch (const std::exception& e) {
                std::cerr << "[DataRegistry] WARNING: bad gem_tier record skipped: " << e.what() << '\n';
                valid = false;
            }
        }
    } else {
        std::cerr << "[DataRegistry] WARNING: 'gem_tiers' section missing in " << path << '\n';
        valid = false;
    }

    // the remaining optional sections use .value()/.get() which throw
    // type_error on a wrong-type field; guard them so a bad field keeps prior data.
    try {
        // Camera
        if (root.contains("camera") && root["camera"].is_object()) {
            const auto& c = root["camera"];
            camera_.followSpeed = c.value("follow_speed", camera_.followSpeed);
            camera_.baseWidth = c.value("base_width", camera_.baseWidth);
            camera_.baseHeight = c.value("base_height", camera_.baseHeight);
            camera_.zoom = c.value("zoom", camera_.zoom);
        } else {
            std::cerr << "[DataRegistry] WARNING: 'camera' section missing in " << path << '\n';
        }

        // Physics
        if (root.contains("physics") && root["physics"].is_object()) {
            const auto& p = root["physics"];
            physics_.spatialHashCellSize =
                std::max(1.f, p.value("spatial_hash_cell_size", physics_.spatialHashCellSize));
            physics_.enemySeparationStrength = p.value("enemy_separation_strength", physics_.enemySeparationStrength);
            physics_.bulletQueryPadding = p.value("bullet_query_padding", physics_.bulletQueryPadding);
        } else {
            std::cerr << "[DataRegistry] WARNING: 'physics' section missing in " << path << '\n';
        }

        // Magnet
        if (root.contains("magnet") && root["magnet"].is_object()) {
            const auto& m = root["magnet"];
            magnet_.maxSpeed = m.value("max_speed", magnet_.maxSpeed);
            magnet_.stallDistSqThreshold = m.value("stall_distance_sq_threshold", magnet_.stallDistSqThreshold);
            magnet_.easingMinSpeedFraction = m.value("easing_min_speed_fraction", magnet_.easingMinSpeedFraction);
            magnet_.easingAccelWeight = m.value("easing_acceleration_weight", magnet_.easingAccelWeight);
            magnet_.magnetizedSpeedMult = m.value("magnetized_speed_mult", magnet_.magnetizedSpeedMult);
            magnet_.magnetizedSpeedMin = m.value("magnetized_speed_min", magnet_.magnetizedSpeedMin);
        }

        // Gem drop tier-shift by threat level.
        if (root.contains("gem_drops") && root["gem_drops"].is_object()) {
            const auto& g = root["gem_drops"];
            gemDropCfg_.tierShiftPerLevel = g.value("tier_shift_per_level", gemDropCfg_.tierShiftPerLevel);
        }

        // Health pickup spawn configuration.
        if (root.contains("health_pickup") && root["health_pickup"].is_object()) {
            const auto& h = root["health_pickup"];
            healthPickup_.waitMin = h.value("wait_min", healthPickup_.waitMin);
            healthPickup_.waitMax = h.value("wait_max", healthPickup_.waitMax);
            healthPickup_.probability = h.value("probability", healthPickup_.probability);
            healthPickup_.maxCount = h.value("max_count", healthPickup_.maxCount);
            healthPickup_.healAmount = h.value("heal_amount", healthPickup_.healAmount);
            healthPickup_.size = h.value("size", healthPickup_.size);
            healthPickup_.hitboxRadius = h.value("hitbox_radius", healthPickup_.hitboxRadius);
            healthPickup_.lifetime = std::max(0.f, h.value("lifetime", healthPickup_.lifetime));
        }

        // Magnet boost spawn configuration.
        if (root.contains("magnet_boost") && root["magnet_boost"].is_object()) {
            const auto& mb = root["magnet_boost"];
            magnetBoostCfg_.gemThreshold = mb.value("gem_threshold", magnetBoostCfg_.gemThreshold);
            magnetBoostCfg_.waitMin = mb.value("wait_min", magnetBoostCfg_.waitMin);
            magnetBoostCfg_.waitMax = mb.value("wait_max", magnetBoostCfg_.waitMax);
            magnetBoostCfg_.postSpawnDelay = mb.value("post_spawn_delay", magnetBoostCfg_.postSpawnDelay);
            magnetBoostCfg_.maxCount = mb.value("max_count", magnetBoostCfg_.maxCount);
            magnetBoostCfg_.size = mb.value("size", magnetBoostCfg_.size);
            magnetBoostCfg_.hitboxRadius = mb.value("hitbox_radius", magnetBoostCfg_.hitboxRadius);
            magnetBoostCfg_.lifetime = std::max(0.f, mb.value("lifetime", magnetBoostCfg_.lifetime));
        }

        // EC formula
        if (root.contains("ec_formula") && root["ec_formula"].is_object()) {
            const auto& ec = root["ec_formula"];
            ecFormula_.M = ec.value("M", ecFormula_.M);
            ecFormula_.r = ec.value("r", ecFormula_.r);
            ecFormula_.w = ec.value("w", ecFormula_.w);
            ecFormula_.k = ec.value("k", ecFormula_.k);
            ecFormula_.B = ec.value("B", ecFormula_.B);
        }

        // Gem visuals
        if (root.contains("gem_visuals") && root["gem_visuals"].is_object()) {
            const auto& gv = root["gem_visuals"];
            gemVisuals_.scatter = gv.value("scatter", gemVisuals_.scatter);
            if (gv.contains("t1") && gv["t1"].is_object())
                gemVisuals_.t1.size = gv["t1"].value("size", gemVisuals_.t1.size);
            if (gv.contains("t2") && gv["t2"].is_object())
                gemVisuals_.t2.size = gv["t2"].value("size", gemVisuals_.t2.size);
            if (gv.contains("t3") && gv["t3"].is_object())
                gemVisuals_.t3.size = gv["t3"].value("size", gemVisuals_.t3.size);
        }

        // Contact damage
        if (root.contains("contact_damage") && root["contact_damage"].is_object()) {
            const auto& cd = root["contact_damage"];
            contactDamage_.tickInterval = cd.value("tick_interval", contactDamage_.tickInterval);
            contactDamage_.sizeCoeff = cd.value("size_coeff", contactDamage_.sizeCoeff);
            contactDamage_.queryRadiusExtra = cd.value("query_radius_extra", contactDamage_.queryRadiusExtra);
        }

        if (root.contains("hazards") && root["hazards"].is_object()) {
            const auto& h = root["hazards"];
            auto positive = [](float v, float fallback) {
                return std::isfinite(v) && v > 0.f ? v : fallback;
            };
            auto nonNegative = [](float v, float fallback) {
                return std::isfinite(v) && v >= 0.f ? v : fallback;
            };
            if (h.contains("asteroid") && h["asteroid"].is_object()) {
                const auto& a = h["asteroid"];
                hazards_.asteroidMaxCount = std::clamp(a.value("max_count", hazards_.asteroidMaxCount), 1, 30);
                hazards_.asteroidStartCount =
                    std::clamp(a.value("start_count", hazards_.asteroidMaxCount), 0, hazards_.asteroidMaxCount);
                hazards_.asteroidCountPerLevel =
                    nonNegative(a.value("count_per_level", hazards_.asteroidCountPerLevel), 0.f);
                hazards_.asteroidUnlockLevel = std::max(1, a.value("unlock_level", hazards_.asteroidUnlockLevel));
                hazards_.asteroidFirstDelay =
                    nonNegative(a.value("first_spawn_delay", hazards_.asteroidFirstDelay), 5.f);
                hazards_.asteroidSpawnMin = positive(a.value("spawn_interval_min", hazards_.asteroidSpawnMin), 0.857f);
                hazards_.asteroidSpawnMax =
                    std::max(hazards_.asteroidSpawnMin,
                             positive(a.value("spawn_interval_max", hazards_.asteroidSpawnMax), 1.43f));
                hazards_.asteroidSpeedMin = nonNegative(a.value("speed_min", hazards_.asteroidSpeedMin), 44.f);
                hazards_.asteroidSpeedMax = std::max(
                    hazards_.asteroidSpeedMin, nonNegative(a.value("speed_max", hazards_.asteroidSpeedMax), 76.f));
                hazards_.asteroidRadiusMin = positive(a.value("radius_min", hazards_.asteroidRadiusMin), 14.f);
                hazards_.asteroidRadiusMax = std::max(
                    hazards_.asteroidRadiusMin, positive(a.value("radius_max", hazards_.asteroidRadiusMax), 32.f));
                hazards_.asteroidDamage = nonNegative(a.value("damage", hazards_.asteroidDamage), 34.f);
                hazards_.asteroidDamageCap = nonNegative(a.value("damage_cap", hazards_.asteroidDamageCap), 150.f);
                hazards_.asteroidSpawnMargin = nonNegative(a.value("spawn_margin", hazards_.asteroidSpawnMargin), 80.f);
            }
            if (h.contains("black_hole") && h["black_hole"].is_object()) {
                const auto& b = h["black_hole"];
                hazards_.blackHoleMaxCount = std::clamp(b.value("max_count", hazards_.blackHoleMaxCount), 0, 3);
                hazards_.blackHoleUnlockLevel = std::max(1, b.value("unlock_level", hazards_.blackHoleUnlockLevel));
                hazards_.blackHoleFirstDelay =
                    nonNegative(b.value("first_spawn_delay", hazards_.blackHoleFirstDelay), 46.f);
                hazards_.blackHoleSpawnMin = positive(b.value("spawn_interval_min", hazards_.blackHoleSpawnMin), 46.f);
                hazards_.blackHoleSpawnMax =
                    std::max(hazards_.blackHoleSpawnMin,
                             positive(b.value("spawn_interval_max", hazards_.blackHoleSpawnMax), 66.f));
                hazards_.blackHoleDamage = nonNegative(b.value("blast_damage", hazards_.blackHoleDamage), 88.f);
                hazards_.blackHoleSpawnDistanceMin =
                    nonNegative(b.value("spawn_distance_min", hazards_.blackHoleSpawnDistanceMin), 340.f);
                hazards_.blackHoleSpawnDistanceMax =
                    std::max(hazards_.blackHoleSpawnDistanceMin,
                             nonNegative(b.value("spawn_distance_max", hazards_.blackHoleSpawnDistanceMax), 440.f));
            }
            if (h.contains("boss_mine") && h["boss_mine"].is_object()) {
                const auto& m = h["boss_mine"];
                hazards_.bossMineMaxCount = std::clamp(m.value("max_count", hazards_.bossMineMaxCount), 0, 128);
                hazards_.bossMineDamage = nonNegative(m.value("damage", hazards_.bossMineDamage), 62.f);
                hazards_.bossMineLifetime = positive(m.value("lifetime", hazards_.bossMineLifetime), 60.f);
                hazards_.bossMineArmingSeconds =
                    nonNegative(m.value("arming_seconds", hazards_.bossMineArmingSeconds), 0.75f);
                hazards_.bossMineWarningSeconds =
                    nonNegative(m.value("warning_seconds", hazards_.bossMineWarningSeconds), 0.85f);
                hazards_.bossMineSensorRadius =
                    positive(m.value("sensor_radius", hazards_.bossMineSensorRadius), 170.f);
                hazards_.bossMineBlastRadius = positive(m.value("blast_radius", hazards_.bossMineBlastRadius), 118.f);
            }
            if (h.contains("enemy_mine") && h["enemy_mine"].is_object()) {
                const auto& m = h["enemy_mine"];
                // Bomber mines stay at their original ceiling whatever the file says.
                hazards_.enemyMineMaxCount = std::clamp(m.value("max_count", hazards_.enemyMineMaxCount), 0, 16);
                hazards_.enemyMineDamage = nonNegative(m.value("damage", hazards_.enemyMineDamage), 45.f);
                hazards_.enemyMineLifetime = positive(m.value("lifetime", hazards_.enemyMineLifetime), 18.f);
                hazards_.enemyMineArmingSeconds =
                    nonNegative(m.value("arming_seconds", hazards_.enemyMineArmingSeconds), 0.5f);
                hazards_.enemyMineWarningSeconds =
                    nonNegative(m.value("warning_seconds", hazards_.enemyMineWarningSeconds), 0.7f);
                hazards_.enemyMineSensorRadius =
                    positive(m.value("sensor_radius", hazards_.enemyMineSensorRadius), 125.f);
                hazards_.enemyMineBlastRadius = positive(m.value("blast_radius", hazards_.enemyMineBlastRadius), 85.f);
            }
        }

        if (root.contains("enemy_dash_damage_reduction") && root["enemy_dash_damage_reduction"].is_object()) {
            const auto& reduction = root["enemy_dash_damage_reduction"];
            enemyDashDamageReduction_.bossReduction =
                std::clamp(reduction.value("boss", enemyDashDamageReduction_.bossReduction), 0.f, 1.f);
            enemyDashDamageReduction_.regularEnemyReduction =
                std::clamp(reduction.value("regular_enemy", enemyDashDamageReduction_.regularEnemyReduction), 0.f, 1.f);
        }

    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad balance_config field: " << e.what() << '\n';
        valid = false;
    }

    std::cout << "[DataRegistry] Loaded player + gem tier + camera + physics + magnet config from " << path << '\n';
    return valid;
}

// Resolve group proportions once at load time. Systems keep using plain numbers.
// No runtime balancing layer, inheritance graph or per-frame formulas.
bool DataRegistry::applyArcadeBalance(const std::string& path) {
    nlohmann::json j;
    if (!ReadJsonFile(path, j, "DataRegistry"))
        return false;
    try {
        auto positive = [](const nlohmann::json& o, const char* key) {
            const float v = o.at(key).get<float>();
            if (!std::isfinite(v) || v <= 0 || v > 10000)
                throw std::runtime_error(std::string("invalid arcade value: ") + key);
            return v;
        };
        const float diameter = positive(j.at("player"), "diameter");
        const float speed = positive(j.at("player"), "speed");
        worldSpeedScale_ = speed / 300.f;
        const float hitbox = positive(j, "ship_hitbox_ratio");
        if (hitbox > 1)
            throw std::runtime_error("ship_hitbox_ratio must be <= 1");
        const float lengthScale = diameter / 48.f;
        const float enemySize = positive(j, "enemy_size_multiplier"),
                    enemySpeed = positive(j, "enemy_speed_multiplier");
        const float bulletSize = positive(j, "projectile_size_multiplier"),
                    bulletSpeed = positive(j, "projectile_speed_multiplier");
        const float range = diameter * positive(j, "combat_range_ratio");
        auto projectile = [&](const std::string& group) {
            const auto& g = j.at("projectiles").at(group);
            return std::pair<float, float>{diameter * .5f * positive(g, "size") * bulletSize,
                                           speed * positive(g, "speed") * bulletSpeed};
        };
        player_.visualSize = diameter * .5f;
        player_.hitboxRadius = player_.visualSize * hitbox;
        player_.speed = speed * j.at("player").value("move_speed_multiplier", 1.f);
        player_.dashSpeed =
            speed * positive(j.at("player"), "dash_speed_ratio") * j.at("player").value("dash_speed_multiplier", 1.f);
        player_.magnetRadius = diameter * (j.at("player").contains("magnet_radius_ratio")
                                               ? positive(j.at("player"), "magnet_radius_ratio")
                                               : 4.0f);
        player_.gemCollectionRadius = diameter * .75f;
        player_.pickupCollectionRadius = diameter * .65f;
        const auto hostile = projectile("enemy");
        for (auto& [id, e] : enemies_) {
            e.collisionRatio = hitbox;
            if (id == "boss") {
                const auto& b = j.at("boss");
                const float mult = positive(j, "boss_size_multiplier");
                e.easySize = diameter * .5f * positive(b, "size_start") * mult;
                e.hardSize = diameter * .5f * positive(b, "size_end") * mult;
                e.easySpeed = speed * positive(b, "speed_start");
                e.hardSpeed = speed * positive(b, "speed_end");
                continue;
            }
            const auto& group = j.at("enemies").at(e.balanceGroup);
            e.size = diameter * .5f * positive(group, "size") * enemySize;
            e.hitboxRadius = e.size * hitbox;
            e.speed = speed * positive(group, "speed") * enemySpeed;
            e.dashSpeed = speed * positive(j, "enemy_dash_speed_ratio") * enemySpeed;
            e.attackRange = (e.attackRange > 0.f) ? (e.attackRange * lengthScale)
                                                  : (id == "gamma" ? 300.f * lengthScale : range);
            e.flankOffset = range * .6f;
            e.flankSpeedRampDistance = range * .225f;
            e.fireBulletRadius = hostile.first;
            e.fireBulletSpeed = hostile.second;
        }
        for (auto& w : weapons_) {
            const auto p = projectile(w.projectileGroup);
            w.bulletSize = p.first;
            w.bulletSpeed = p.second;
            for (auto& effect : w.effects)
                if (effect.type == BulletEffectType::AOE)
                    effect.p1 *= lengthScale;
        }
        bossAbilities_.bulletSpraySpeed = hostile.second;
        bossAbilities_.bulletSprayRadius = hostile.first;
        bossAbilities_.chargeSpeed = speed * positive(j.at("boss"), "charge_speed");
        bossAbilities_.swarmSpawnRadius *= lengthScale;
        bulletEffectDefaults_.decoyAttractRadius *= lengthScale;
        const float itemScale = positive(j, "pickup_size_multiplier");
        const float gem = diameter * positive(j.at("items"), "gem_radius") * itemScale;
        gemVisuals_.t1.size = gem;
        gemVisuals_.t2.size = gem * 1.15f;
        gemVisuals_.t3.size = gem * 1.3f;
        for (int t = 0; t < 3; ++t)
            gemTiers_[t].hitboxRadius = gem * (1.f + .15f * t);
        const float pickup = diameter * .5f * positive(j.at("items"), "pickup_size") * itemScale;
        healthPickup_.size = magnetBoostCfg_.size = pickup;
        healthPickup_.hitboxRadius = magnetBoostCfg_.hitboxRadius = pickup * 1.6f;
        vfx_.weaponPickupRadius = pickup * 1.6f;
        const float density = positive(j, "crowd_density");
        dna_.scaling.enemyCapBase = std::max(1, (int)std::lround(dna_.scaling.enemyCapBase * density));
        dna_.scaling.enemyCapAmplitude = (int)std::lround(dna_.scaling.enemyCapAmplitude * density);
        dna_.scaling.budgetBase *= density;
        dna_.scaling.budgetAmplitude *= density;
        // Capacity is a purchasing invariant, not a crowd-density control.
        dna_.scaling.speedMultCap = positive(j, "enemy_speed_cap");
        return true;
    } catch (const std::exception& ex) {
        std::cerr << "[DataRegistry] ERROR: arcade balance: " << ex.what() << '\n';
        return false;
    }
}
