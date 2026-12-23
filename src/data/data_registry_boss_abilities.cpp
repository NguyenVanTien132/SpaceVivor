#include "data/data_registry.hpp"
#include "data/json_utils.hpp"
#include "systems/screen_noise.hpp"

#include <algorithm>
#include <iostream>

bool DataRegistry::loadBossAbilities(const std::string& path) {
    nlohmann::json root;
    if (!ReadOptionalJsonFile(path, root, "DataRegistry"))
        return false;
    bool valid = true;
    try {
        if (root.contains("bullet_spray") && root["bullet_spray"].is_object()) {
            const auto& bs = root["bullet_spray"];
            bossAbilities_.bulletSprayCooldown = bs.value("cooldown", bossAbilities_.bulletSprayCooldown);
            bossAbilities_.bulletSprayCount = bs.value("count", bossAbilities_.bulletSprayCount);
            bossAbilities_.bulletSpraySpeed = bs.value("speed", bossAbilities_.bulletSpraySpeed);
            bossAbilities_.bulletSprayDamage = bs.value("damage", bossAbilities_.bulletSprayDamage);
            bossAbilities_.bulletSprayLifetime = bs.value("lifetime", bossAbilities_.bulletSprayLifetime);
            bossAbilities_.bulletSprayRadius = bs.value("radius", bossAbilities_.bulletSprayRadius);
            bossAbilities_.bulletSprayFanDegrees = bs.value("fan_degrees", bossAbilities_.bulletSprayFanDegrees);
            bossAbilities_.sprayPincerOffsetDegrees =
                bs.value("pincer_offset_degrees", bossAbilities_.sprayPincerOffsetDegrees);
            bossAbilities_.unlockSprayPincer = bs.value("unlock_pincer", bossAbilities_.unlockSprayPincer);
            bossAbilities_.sprayPincerChance = bs.value("pincer_chance", bossAbilities_.sprayPincerChance);
            if (bs.contains("slow_bullet") && bs["slow_bullet"].is_object()) {
                const auto& sb = bs["slow_bullet"];
                bossAbilities_.unlockSlowBullet = sb.value("unlock", bossAbilities_.unlockSlowBullet);
                bossAbilities_.slowBulletChance = sb.value("chance", bossAbilities_.slowBulletChance);
                bossAbilities_.slowBulletChanceMax = sb.value("chance_max", bossAbilities_.slowBulletChanceMax);
                bossAbilities_.slowBulletSeconds = sb.value("seconds", bossAbilities_.slowBulletSeconds);
                bossAbilities_.slowBulletFraction = sb.value("fraction", bossAbilities_.slowBulletFraction);
            }
            if (bs.contains("split_bullet") && bs["split_bullet"].is_object()) {
                const auto& sp = bs["split_bullet"];
                bossAbilities_.unlockSplitBullet = sp.value("unlock", bossAbilities_.unlockSplitBullet);
                bossAbilities_.splitBulletChance = sp.value("chance", bossAbilities_.splitBulletChance);
                bossAbilities_.splitBulletChanceMax = sp.value("chance_max", bossAbilities_.splitBulletChanceMax);
                bossAbilities_.splitDamageMult = sp.value("damage_mult", bossAbilities_.splitDamageMult);
                bossAbilities_.splitChildLifetime = sp.value("child_lifetime", bossAbilities_.splitChildLifetime);
                bossAbilities_.splitChildRadiusMult =
                    sp.value("child_radius_mult", bossAbilities_.splitChildRadiusMult);
                bossAbilities_.splitSpreadMin = sp.value("spread_min", bossAbilities_.splitSpreadMin);
                bossAbilities_.splitSpreadMax = sp.value("spread_max", bossAbilities_.splitSpreadMax);
            }
            if (bs.contains("accel_bullet") && bs["accel_bullet"].is_object()) {
                const auto& ac = bs["accel_bullet"];
                bossAbilities_.unlockAccelBullet = ac.value("unlock", bossAbilities_.unlockAccelBullet);
                bossAbilities_.accelBulletChance = ac.value("chance", bossAbilities_.accelBulletChance);
                bossAbilities_.accelBulletChanceMax = ac.value("chance_max", bossAbilities_.accelBulletChanceMax);
                bossAbilities_.accelStartSpeedMult = ac.value("start_speed_mult", bossAbilities_.accelStartSpeedMult);
                bossAbilities_.accelEndSpeedMult = ac.value("end_speed_mult", bossAbilities_.accelEndSpeedMult);
                bossAbilities_.accelSeconds = ac.value("seconds", bossAbilities_.accelSeconds);
            }
            bossAbilities_.bulletSprayCount = std::max(1, bossAbilities_.bulletSprayCount);
            bossAbilities_.bulletSprayFanDegrees = std::clamp(bossAbilities_.bulletSprayFanDegrees, 1.f, 170.f);
            // All specials share one roll, so keep each chance in [0, 1]; the roll just stops at 1.
            for (float* chance : {&bossAbilities_.slowBulletChance, &bossAbilities_.slowBulletChanceMax,
                                  &bossAbilities_.splitBulletChance, &bossAbilities_.splitBulletChanceMax,
                                  &bossAbilities_.accelBulletChance, &bossAbilities_.accelBulletChanceMax})
                *chance = std::clamp(*chance, 0.f, 1.f);
            bossAbilities_.slowBulletChanceMax = std::max(bossAbilities_.slowBulletChance, bossAbilities_.slowBulletChanceMax);
            bossAbilities_.splitBulletChanceMax =
                std::max(bossAbilities_.splitBulletChance, bossAbilities_.splitBulletChanceMax);
            bossAbilities_.accelBulletChanceMax =
                std::max(bossAbilities_.accelBulletChance, bossAbilities_.accelBulletChanceMax);
            bossAbilities_.accelStartSpeedMult = std::max(0.05f, bossAbilities_.accelStartSpeedMult);
            bossAbilities_.accelEndSpeedMult = std::max(0.05f, bossAbilities_.accelEndSpeedMult);
            bossAbilities_.accelSeconds = std::max(0.1f, bossAbilities_.accelSeconds);
            bossAbilities_.slowBulletFraction = std::clamp(bossAbilities_.slowBulletFraction, 0.f, 0.9f);
            bossAbilities_.splitSpreadMin = std::max(0.f, bossAbilities_.splitSpreadMin);
            bossAbilities_.splitSpreadMax = std::max(bossAbilities_.splitSpreadMin, bossAbilities_.splitSpreadMax);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/bullet_spray field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("charge_attack") && root["charge_attack"].is_object()) {
            const auto& ca = root["charge_attack"];
            bossAbilities_.chargeCooldown = ca.value("cooldown", bossAbilities_.chargeCooldown);
            bossAbilities_.chargeWarningTime = ca.value("warning_time", bossAbilities_.chargeWarningTime);
            bossAbilities_.chargeSpeed = ca.value("speed", bossAbilities_.chargeSpeed);
            bossAbilities_.chargeDuration = ca.value("duration", bossAbilities_.chargeDuration);
            bossAbilities_.chargeDamage = ca.value("damage", bossAbilities_.chargeDamage);
            bossAbilities_.chargeTurnRate = ca.value("turn_rate", bossAbilities_.chargeTurnRate);
            bossAbilities_.chargeWarningFloor = ca.value("warning_floor", bossAbilities_.chargeWarningFloor);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/charge_attack field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("summon_swarm") && root["summon_swarm"].is_object()) {
            const auto& ss = root["summon_swarm"];
            bossAbilities_.summonCooldown = ss.value("cooldown", bossAbilities_.summonCooldown);
            bossAbilities_.summonCount = ss.value("count", bossAbilities_.summonCount);
            bossAbilities_.minionSpeedMult = ss.value("minion_speed_mult", bossAbilities_.minionSpeedMult);
            bossAbilities_.minionHpMult = ss.value("minion_hp_mult", bossAbilities_.minionHpMult);
            bossAbilities_.swarmSpawnRadius = ss.value("swarm_spawn_radius", bossAbilities_.swarmSpawnRadius);
            bossAbilities_.summonConeHalfAngle = ss.value("cone_half_angle", bossAbilities_.summonConeHalfAngle);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/summon_swarm field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("loadout") && root["loadout"].is_object()) {
            const auto& lo = root["loadout"];
            bossAbilities_.loadoutSecondSlotLevel =
                lo.value("second_slot_level", bossAbilities_.loadoutSecondSlotLevel);
            bossAbilities_.loadoutThirdSlotLevel = lo.value("third_slot_level", bossAbilities_.loadoutThirdSlotLevel);
            bossAbilities_.castGapSeconds = lo.value("cast_gap_seconds", bossAbilities_.castGapSeconds);
            if (lo.contains("unlock_levels") && lo["unlock_levels"].is_object()) {
                const auto& ul = lo["unlock_levels"];
                bossAbilities_.unlockCharge = ul.value("charge", bossAbilities_.unlockCharge);
                bossAbilities_.unlockSpray = ul.value("spray", bossAbilities_.unlockSpray);
                bossAbilities_.unlockSummon = ul.value("summon", bossAbilities_.unlockSummon);
                bossAbilities_.unlockMutationField = ul.value("mutation_field", bossAbilities_.unlockMutationField);
                bossAbilities_.unlockMineRing = ul.value("mine_ring", bossAbilities_.unlockMineRing);
                bossAbilities_.unlockNoise = ul.value("noise", bossAbilities_.unlockNoise);
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/loadout field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("mine_ring") && root["mine_ring"].is_object()) {
            const auto& mr = root["mine_ring"];
            bossAbilities_.mineRingRings = mr.value("rings", bossAbilities_.mineRingRings);
            bossAbilities_.mineRingMargin = mr.value("margin", bossAbilities_.mineRingMargin);
            bossAbilities_.mineRingGap = mr.value("ring_gap", bossAbilities_.mineRingGap);
            bossAbilities_.mineRingSpacingFactor = mr.value("spacing_factor", bossAbilities_.mineRingSpacingFactor);
            bossAbilities_.mineRingTriggerHpFraction =
                mr.value("trigger_hp_fraction", bossAbilities_.mineRingTriggerHpFraction);
            bossAbilities_.mineRingSpacingFactorMin =
                mr.value("spacing_factor_min", bossAbilities_.mineRingSpacingFactorMin);
            bossAbilities_.mineRingSensorRadius = mr.value("sensor_radius", bossAbilities_.mineRingSensorRadius);
            bossAbilities_.mineRingLifetime = mr.value("lifetime", bossAbilities_.mineRingLifetime);
            bossAbilities_.mineRingArming = mr.value("arming_seconds", bossAbilities_.mineRingArming);
            bossAbilities_.mineRingRetrySeconds = mr.value("retry_seconds", bossAbilities_.mineRingRetrySeconds);
            bossAbilities_.mineRingRings = std::clamp(bossAbilities_.mineRingRings, 1, 4);
            bossAbilities_.mineRingSpacingFactor = std::clamp(bossAbilities_.mineRingSpacingFactor, 0.3f, 1.5f);
            bossAbilities_.mineRingTriggerHpFraction = std::clamp(bossAbilities_.mineRingTriggerHpFraction, 0.05f, 0.95f);
            bossAbilities_.mineRingSpacingFactorMin =
                std::clamp(bossAbilities_.mineRingSpacingFactorMin, 0.3f, bossAbilities_.mineRingSpacingFactor);
            bossAbilities_.mineRingSensorRadius = std::max(40.f, bossAbilities_.mineRingSensorRadius);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/mine_ring field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("noise") && root["noise"].is_object()) {
            const auto& nz = root["noise"];
            auto& b = bossAbilities_;
            b.noiseBlendSeconds = nz.value("blend_seconds", b.noiseBlendSeconds);
            b.noiseDecaySeconds = nz.value("decay_seconds", b.noiseDecaySeconds);
            b.noiseCloudCount = nz.value("cloud_count", b.noiseCloudCount);
            b.noiseCloudCountMax = nz.value("cloud_count_max", b.noiseCloudCountMax);
            b.noiseDiameterMin = nz.value("diameter_min", b.noiseDiameterMin);
            b.noiseDiameterMax = nz.value("diameter_max", b.noiseDiameterMax);
            b.noiseDiameterMaxAtMaxThreat = nz.value("diameter_max_at_max_threat", b.noiseDiameterMaxAtMaxThreat);
            b.noiseSpeed = nz.value("speed", b.noiseSpeed);
            b.noiseSpeedMax = nz.value("speed_max", b.noiseSpeedMax);
            b.noiseAlpha = nz.value("alpha", b.noiseAlpha);
            b.noiseAlphaMax = nz.value("alpha_max", b.noiseAlphaMax);
            b.noiseLifeMin = nz.value("life_min", b.noiseLifeMin);
            b.noiseLifeMax = nz.value("life_max", b.noiseLifeMax);
            b.noiseSafeCoverage = nz.value("safe_coverage", b.noiseSafeCoverage);
            b.noiseSafeRadius = nz.value("safe_radius", b.noiseSafeRadius);
            // Keep the screen readable whatever the file says: the fog can never be fully opaque, and the
            // centre of the view always keeps at least 40% of the picture.
            b.noiseBlendSeconds = std::max(0.1f, b.noiseBlendSeconds);
            b.noiseDecaySeconds = std::max(0.5f, b.noiseDecaySeconds);
            b.noiseCloudCount = std::clamp(b.noiseCloudCount, 0, kMaxFogClouds);
            b.noiseCloudCountMax = std::clamp(b.noiseCloudCountMax, b.noiseCloudCount, kMaxFogClouds);
            b.noiseDiameterMin = std::max(320.f, b.noiseDiameterMin);
            b.noiseDiameterMax = std::max(b.noiseDiameterMin, b.noiseDiameterMax);
            b.noiseDiameterMaxAtMaxThreat = std::max(b.noiseDiameterMax, b.noiseDiameterMaxAtMaxThreat);
            b.noiseSpeed = std::max(0.f, b.noiseSpeed);
            b.noiseSpeedMax = std::max(b.noiseSpeed, b.noiseSpeedMax);
            b.noiseAlpha = std::clamp(b.noiseAlpha, 0.f, 0.9f);
            b.noiseAlphaMax = std::clamp(b.noiseAlphaMax, b.noiseAlpha, 0.9f);
            b.noiseLifeMin = std::max(3.f, b.noiseLifeMin);
            b.noiseLifeMax = std::max(b.noiseLifeMin, b.noiseLifeMax);
            b.noiseSafeCoverage = std::clamp(b.noiseSafeCoverage, 0.f, 0.6f);
            b.noiseSafeRadius = std::clamp(b.noiseSafeRadius, 0.f, 400.f);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/noise field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("mutation_field") && root["mutation_field"].is_object()) {
            const auto& mf = root["mutation_field"];
            bossAbilities_.mutationChanceBase = mf.value("chance_base", bossAbilities_.mutationChanceBase);
            bossAbilities_.mutationChanceBaseMax = mf.value("chance_base_max", bossAbilities_.mutationChanceBaseMax);
            bossAbilities_.mutationChanceRampPerSecond =
                mf.value("chance_ramp_per_second", bossAbilities_.mutationChanceRampPerSecond);
            bossAbilities_.mutationChanceMax = mf.value("chance_max", bossAbilities_.mutationChanceMax);
            bossAbilities_.mutationMaxConcurrentRanged =
                mf.value("max_concurrent_ranged", bossAbilities_.mutationMaxConcurrentRanged);
            bossAbilities_.mutationRangedMinThreat =
                mf.value("ranged_min_threat", bossAbilities_.mutationRangedMinThreat);
            if (mf.contains("mutation_weights") && mf["mutation_weights"].is_object()) {
                const auto& weights = mf["mutation_weights"];
                bossAbilities_.mutationDashWeight = weights.value("dash", bossAbilities_.mutationDashWeight);
                bossAbilities_.mutationRangedWeight = weights.value("ranged", bossAbilities_.mutationRangedWeight);
                bossAbilities_.mutationStatsWeight = weights.value("stats", bossAbilities_.mutationStatsWeight);
            }
            if (mf.contains("stat_mutation") && mf["stat_mutation"].is_object()) {
                const auto& stats = mf["stat_mutation"];
                bossAbilities_.mutationHpBonusPerStack =
                    stats.value("hp_bonus_per_stack", bossAbilities_.mutationHpBonusPerStack);
                bossAbilities_.mutationSpeedBonusPerStack =
                    stats.value("speed_bonus_per_stack", bossAbilities_.mutationSpeedBonusPerStack);
                bossAbilities_.mutationHitboxBonusPerStack =
                    stats.value("hitbox_bonus_per_stack", bossAbilities_.mutationHitboxBonusPerStack);
            }
            // Probabilities must stay in [0, 1] and the ramp cannot lower the chance.
            bossAbilities_.mutationChanceBase = std::clamp(bossAbilities_.mutationChanceBase, 0.f, 1.f);
            bossAbilities_.mutationChanceBaseMax =
                std::clamp(bossAbilities_.mutationChanceBaseMax, bossAbilities_.mutationChanceBase, 1.f);
            bossAbilities_.mutationChanceMax =
                std::clamp(bossAbilities_.mutationChanceMax, bossAbilities_.mutationChanceBaseMax, 1.f);
            bossAbilities_.mutationChanceRampPerSecond = std::max(0.f, bossAbilities_.mutationChanceRampPerSecond);
            bossAbilities_.mutationMaxConcurrentRanged = std::max(0, bossAbilities_.mutationMaxConcurrentRanged);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/mutation_field field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("ability_scaling") && root["ability_scaling"].is_object()) {
            const auto& as = root["ability_scaling"];
            bossAbilities_.scalingCooldownMultPerLevel =
                as.value("cooldown_mult_per_level", bossAbilities_.scalingCooldownMultPerLevel);
            bossAbilities_.scalingCooldownMultFloor =
                as.value("cooldown_mult_floor", bossAbilities_.scalingCooldownMultFloor);
            bossAbilities_.scalingThreatLevelEnd = as.value("threat_level_end", bossAbilities_.scalingThreatLevelEnd);
            bossAbilities_.scalingSprayCountMax = as.value("spray_count_max", bossAbilities_.scalingSprayCountMax);
            bossAbilities_.scalingSprayFanDegreesMax =
                as.value("spray_fan_degrees_max", bossAbilities_.scalingSprayFanDegreesMax);
            bossAbilities_.scalingSprayLifetimeMax =
                as.value("spray_lifetime_max", bossAbilities_.scalingSprayLifetimeMax);
            bossAbilities_.scalingChargeWarningMin =
                as.value("charge_warning_min", bossAbilities_.scalingChargeWarningMin);
            bossAbilities_.scalingChargeDurationMax =
                as.value("charge_duration_max", bossAbilities_.scalingChargeDurationMax);
            bossAbilities_.scalingDamageMultPerLevel =
                as.value("damage_mult_per_level", bossAbilities_.scalingDamageMultPerLevel);
            bossAbilities_.scalingDamageMultCap = as.value("damage_mult_cap", bossAbilities_.scalingDamageMultCap);
            bossAbilities_.scalingSwarmCountPerLevel =
                as.value("swarm_count_per_level", bossAbilities_.scalingSwarmCountPerLevel);
            bossAbilities_.scalingSwarmCountMax = as.value("swarm_count_max", bossAbilities_.scalingSwarmCountMax);
            bossAbilities_.scalingCastGapReduction =
                as.value("cast_gap_reduction", bossAbilities_.scalingCastGapReduction);
            bossAbilities_.scalingSpraySpeedBonus =
                as.value("spray_speed_bonus", bossAbilities_.scalingSpraySpeedBonus);
            bossAbilities_.scalingChargeSpeedBonus =
                as.value("charge_speed_bonus", bossAbilities_.scalingChargeSpeedBonus);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad boss_abilities/ability_scaling field: " << e.what() << '\n';
        valid = false;
    }
    std::cout << "[DataRegistry] Loaded boss abilities config from " << path << '\n';
    return valid;
}
