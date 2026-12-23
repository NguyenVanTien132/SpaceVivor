#include "data/data_registry.hpp"
#include "data/json_utils.hpp"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <iostream>
#include <cmath>

bool DataRegistry::loadEnemies(const std::string& path) {
    nlohmann::json root;
    if (!ReadJsonFile(path, root, "DataRegistry"))
        return false;

    if (!root.contains("enemies") || !root["enemies"].is_array()) {
        std::cerr << "[DataRegistry] ERROR: 'enemies' array missing in " << path << '\n';
        return false;
    }

    // Clear stale records so enemies removed from JSON do not persist on hot reload.
    enemies_.clear();
    bool valid = true;
    for (const auto& j : root["enemies"]) {
        // 'id' is required; skip the record if it is absent.
        if (!j.contains("id") || !j["id"].is_string()) {
            std::cerr << "[DataRegistry] WARNING: enemy record missing required 'id', skipping\n";
            valid = false;
            continue;
        }

        // .value()/.get() throw type_error on a wrong-type field; catch per
        // record so a single bad record is skipped instead of crashing the load.
        try {
            EnemyData d;
            d.id = j["id"].get<std::string>();
            d.balanceGroup = j.value("balance_group", d.balanceGroup);

            // All remaining fields are optional; use struct defaults if absent.
            d.size = j.value("size", d.size);
            d.hitboxRadius = j.value("hitbox_radius", d.size);
            d.hp = j.value("hp", d.hp);
            d.hpScale = std::clamp(j.value("hp_scale", d.hpScale), 0.f, 1.f);
            d.speed = j.value("speed", d.speed);
            d.movementType = j.value("movement_type", d.movementType);
            d.turnRate = j.value("turn_rate", d.turnRate);
            d.unlockLevel = j.value("unlock_level", d.unlockLevel);
            d.baseWeight = j.value("base_weight", d.baseWeight);
            d.weightDecay = j.value("weight_decay", d.weightDecay);
            d.spawnCost = j.value("spawn_cost", d.spawnCost);
            if (d.id.empty() || d.unlockLevel < 1 || (d.id != "boss" && d.spawnCost <= 0) ||
                !std::isfinite(d.baseWeight) || d.baseWeight < 0.f || d.baseWeight > 10000.f ||
                !std::isfinite(d.weightDecay) || d.weightDecay <= 0.f || d.weightDecay > 1.f) {
                std::cerr << "[DataRegistry] ERROR: invalid spawn economics for '" << d.id << "'\n";
                valid = false;
            }
            if (j.contains("gem_weights") && j["gem_weights"].is_array() && j["gem_weights"].size() == 3) {
                const auto& gw = j["gem_weights"];
                d.gemWeights[0] = gw[0].get<float>();
                d.gemWeights[1] = gw[1].get<float>();
                d.gemWeights[2] = gw[2].get<float>();
                if (d.gemWeights[0] < 0.f || d.gemWeights[1] < 0.f || d.gemWeights[2] < 0.f ||
                    d.gemWeights[0] + d.gemWeights[1] + d.gemWeights[2] <= 0.f) {
                    std::cerr << "[DataRegistry] ERROR: enemy '" << d.id << "' has invalid gem_weights\n";
                    valid = false;
                }
            } else {
                std::cerr << "[DataRegistry] ERROR: enemy '" << d.id << "' requires exactly three gem_weights\n";
                valid = false;
            }
            d.fireCooldown = j.value("fire_cooldown", d.fireCooldown);
            d.fireCooldownMin = j.value("fire_cooldown_min", d.fireCooldownMin);
            d.fireBulletSpeed = j.value("fire_bullet_speed", d.fireBulletSpeed);
            d.fireBulletDamage = j.value("fire_bullet_damage", d.fireBulletDamage);
            d.fireBulletLifetime = j.value("fire_bullet_lifetime", d.fireBulletLifetime);
            d.fireBulletRadius = j.value("fire_bullet_radius", d.fireBulletRadius);
            d.fireTelegraphTime = j.value("fire_telegraph_time", d.fireTelegraphTime);
            d.turnRateNormal = j.value("turn_rate_normal", d.turnRateNormal);
            d.attackRange = j.value("attack_range", (d.id == "boss" ? 80.f : 0.f));
            d.flankOffset = j.value("flank_offset", d.flankOffset);
            d.flankSpeedRampDistance = j.value("flank_speed_ramp_distance", d.flankSpeedRampDistance);
            d.phase0Dur = j.value("phase0_duration", d.phase0Dur);
            d.phase1Dur = j.value("phase1_duration", d.phase1Dur);
            d.phase2Dur = j.value("phase2_duration", d.phase2Dur);
            d.dashSpeed = j.value("dash_speed", d.dashSpeed);
            d.phase0ApproachSpeedMult = j.value("phase0_approach_speed_mult", d.phase0ApproachSpeedMult);
            d.phase1FrictionDecay = j.value("phase1_friction_decay", d.phase1FrictionDecay);
            d.phase1InterceptLookahead = j.value("phase1_intercept_lookahead", d.phase1InterceptLookahead);
            d.easySize = j.value("easy_size", d.easySize);
            d.hardSize = j.value("hard_size", d.hardSize);
            d.easySpeed = j.value("easy_speed", d.easySpeed);
            d.hardSpeed = j.value("hard_speed", d.hardSpeed);
            if (j.contains("mechanic")) {
                const auto& m = j.at("mechanic");
                auto& t = d.mechanic;
                const auto kind = m.at("kind").get<std::string>();
                if (kind == "carrier")
                    t.kind = EnemyMechanic::Carrier;
                else if (kind == "poison")
                    t.kind = EnemyMechanic::Poison;
                else if (kind == "bomber")
                    t.kind = EnemyMechanic::Bomber;
                else if (kind == "sonic")
                    t.kind = EnemyMechanic::Sonic;
                else
                    throw std::runtime_error("unknown enemy mechanic");
                auto read = [&](const char* key, float& value, float minimum, float maximum) {
                    value = m.value(key, value);
                    if (!std::isfinite(value) || value < minimum || value > maximum)
                        throw std::runtime_error(std::string("invalid mechanic field: ") + key);
                };
                read("throw_range", t.throwRange, .1f, 30.f);
                read("throw_speed", t.throwSpeed, .1f, 4.f);
                read("windup", t.windup, .1f, 10.f);
                read("aim_lock", t.aimLock, 0.f, t.windup);
                read("recovery", t.recovery, .1f, 10.f);
                read("throw_cooldown", t.throwCooldown, .1f, 30.f);
                read("carried_speed_multiplier", t.carriedSpeedMultiplier, .1f, 1.f);
                read("small_rock_diameter", t.smallRockDiameter, .25f, 3.f);
                read("large_rock_diameter", t.largeRockDiameter, t.smallRockDiameter, 4.f);
                read("large_chance", t.largeChance, 0.f, 1.f);
                read("large_chance_per_level", t.largeChancePerLevel, 0.f, 1.f);
                read("large_chance_max", t.largeChanceMax, t.largeChance, 1.f);
                read("trail_width", t.trailWidth, .1f, 4.f);
                read("trail_lifetime", t.trailLifetime, .1f, 15.f);
                read("trail_warning", t.trailWarning, 0.f, t.trailLifetime);
                read("poison_dps", t.poisonDps, 0.f, 300.f);
                read("poison_cd_slow_min", t.poisonCdSlowMin, 0.f, .9f);
                read("poison_cd_slow_max", t.poisonCdSlowMax, t.poisonCdSlowMin, .9f);
                read("poison_cd_slow_seconds", t.poisonCdSlowSeconds, .1f, 10.f);
                auto readInt = [&](const char* key, int& value, int minimum, int maximum) {
                    float v = static_cast<float>(value);
                    read(key, v, static_cast<float>(minimum), static_cast<float>(maximum));
                    value = static_cast<int>(v);
                };
                readInt("scale_end_level", t.scaleEndLevel, 2, 200);
                readInt("sonic_shots", t.sonicShots, 1, 3);
                if (m.contains("sonic_cooldowns")) {
                    const auto& cd = m.at("sonic_cooldowns");
                    if (!cd.is_array() || cd.size() < static_cast<size_t>(t.sonicShots))
                        throw std::runtime_error("invalid mechanic field: sonic_cooldowns");
                    for (int i = 0; i < 3 && i < static_cast<int>(cd.size()); ++i) {
                        t.sonicCooldowns[i] = cd[i].get<float>();
                        if (!std::isfinite(t.sonicCooldowns[i]) || t.sonicCooldowns[i] < .1f ||
                            t.sonicCooldowns[i] > 30.f)
                            throw std::runtime_error("invalid mechanic field: sonic_cooldowns");
                    }
                }
                read("sonic_half_angle", t.sonicHalfAngle, 5.f, 90.f);
                read("sonic_speed", t.sonicSpeed, .2f, 6.f);
                read("sonic_lifetime_min", t.sonicLifetimeMin, .2f, 10.f);
                read("sonic_lifetime_max", t.sonicLifetimeMax, t.sonicLifetimeMin, 10.f);
                read("sonic_slow_min", t.sonicSlowMin, 0.f, .9f);
                read("sonic_slow_max", t.sonicSlowMax, t.sonicSlowMin, .9f);
                read("sonic_falloff", t.sonicFalloff, 0.f, 1.f);
                read("sonic_slow_seconds", t.sonicSlowSeconds, .1f, 10.f);
                read("sonic_edge_inset", t.sonicEdgeInset, 0.f, .5f);
                readInt("sonic_max_active", t.sonicMaxActive, 1, 20);
                readInt("sonic_max_active_late", t.sonicMaxActiveLate, t.sonicMaxActive, 20);
                readInt("sonic_wave_cap", t.sonicWaveCap, 1, 20);
                read("fuse", t.fuse, .02f, 10.f);
                read("blast_radius", t.blastRadius, .1f, 10.f);
                read("blast_damage", t.blastDamage, 0.f, 1000.f);
                read("lunge_range", t.lungeRange, .5f, 20.f);
                read("lunge_speed", t.lungeSpeed, .5f, 6.f);
                read("lunge_duration", t.lungeDuration, .1f, 3.f);
                read("mine_range", t.mineRange, .5f, 30.f);
                read("death_fuse", t.deathFuse, .02f, 5.f);
                read("death_radius_mult", t.deathRadiusMult, .1f, 1.f);
                read("death_damage_mult", t.deathDamageMult, 0.f, 1.f);
            }

            // Presentation. "color" is [r,g,b] or [r,g,b,a]; "sprite" names a
            // SpriteType and is resolved at spawn time so this loader stays free
            // of a render dependency.
            if (j.contains("color") && j["color"].is_array()) {
                const auto& c = j["color"];
                auto ch = [&](std::size_t i, uint8_t fallback) -> uint8_t {
                    if (i >= c.size() || !c[i].is_number())
                        return fallback;
                    return static_cast<uint8_t>(std::clamp(c[i].get<int>(), 0, 255));
                };
                d.colorR = ch(0, d.colorR);
                d.colorG = ch(1, d.colorG);
                d.colorB = ch(2, d.colorB);
                d.colorA = ch(3, d.colorA);
            }
            d.sprite = j.value("sprite", d.sprite);

            if (!enemies_.emplace(d.id, d).second) {
                std::cerr << "[DataRegistry] ERROR: duplicate enemy id '" << d.id << "'\n";
                valid = false;
            }
        } catch (const std::exception& e) {
            std::cerr << "[DataRegistry] WARNING: bad enemy record skipped: " << e.what() << '\n';
            valid = false;
        }
    }

    std::cout << "[DataRegistry] Loaded " << enemies_.size() << " enemy records from " << path << '\n';
    return valid;
}
