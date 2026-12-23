#include "data/data_registry.hpp"
#include "data/json_utils.hpp"

#include <algorithm>
#include <iostream>
#include <cmath>

bool DataRegistry::loadEnvironmentDNA(const std::string& path) {
    nlohmann::json root;
    if (!ReadJsonFile(path, root, "DataRegistry"))
        return false;

    // Director globals
    // .value()/.get() throw type_error on a wrong-type field; guard sections.
    try {
        if (root.contains("director") && root["director"].is_object()) {
            const auto& d = root["director"];
            dna_.annularInnerBuffer = d.value("annular_inner_buffer", dna_.annularInnerBuffer);
            dna_.annularOuterExtra = d.value("annular_outer_extra", dna_.annularOuterExtra);
            dna_.directionalBias = d.value("directional_bias", dna_.directionalBias);
            dna_.repoDistMult = d.value("reposition_dist_mult", dna_.repoDistMult);
            dna_.repoCheckInterval = d.value("reposition_check_interval", dna_.repoCheckInterval);
            dna_.bossWarningDuration = d.value("boss_warning_duration", dna_.bossWarningDuration);
            dna_.bossTriggerPct = d.value("boss_trigger_pct", dna_.bossTriggerPct);
            dna_.spawnInterval = d.value("spawn_interval", dna_.spawnInterval);
            dna_.pressureSampleSeconds = d.value("pressure_sample_seconds", dna_.pressureSampleSeconds);
            dna_.pressureHigh = d.value("pressure_high", dna_.pressureHigh);
            dna_.pressureLow = d.value("pressure_low", dna_.pressureLow);
            dna_.pressureRadiusDiameters = d.value("pressure_radius_diameters", dna_.pressureRadiusDiameters);
            dna_.pressureBossWeight = d.value("pressure_boss_weight", dna_.pressureBossWeight);
            dna_.pressureProjectileWeight = d.value("pressure_projectile_weight", dna_.pressureProjectileWeight);
            dna_.pressureProjectileCap = d.value("pressure_projectile_cap", dna_.pressureProjectileCap);
            dna_.pressureCoverageWeight = d.value("pressure_coverage_weight", dna_.pressureCoverageWeight);
            dna_.buildSeconds = d.value("build_seconds", dna_.buildSeconds);
            dna_.peakSeconds = d.value("peak_seconds", dna_.peakSeconds);
            dna_.restSeconds = d.value("rest_seconds", dna_.restSeconds);
            dna_.bossRecoverySeconds = d.value("boss_recovery_seconds", dna_.bossRecoverySeconds);
            dna_.bossAliveBudgetMult =
                std::clamp(d.value("boss_alive_budget_mult", dna_.bossAliveBudgetMult), 0.f, 1.f);
            dna_.spawnReactionSeconds = d.value("spawn_reaction_seconds", dna_.spawnReactionSeconds);
        }

        // Phase rate multipliers
        if (root.contains("phase_rates") && root["phase_rates"].is_object()) {
            const auto& p = root["phase_rates"];
            dna_.earlyEndPct = p.value("early_end_pct", dna_.earlyEndPct);
            dna_.midEndPct = p.value("mid_end_pct", dna_.midEndPct);
            dna_.earlyRate = p.value("early_rate", dna_.earlyRate);
            dna_.midRate = p.value("mid_rate", dna_.midRate);
            dna_.lateRateStart = p.value("late_rate_start", dna_.lateRateStart);
            dna_.lateRateEnd = p.value("late_rate_end", dna_.lateRateEnd);
        }

        // Procedural scaling parameters
        if (root.contains("scaling") && root["scaling"].is_object()) {
            const auto& s = root["scaling"];
            dna_.scaling.enemyCapBase = s.value("enemy_cap_base", dna_.scaling.enemyCapBase);
            dna_.scaling.enemyCapAmplitude = s.value("enemy_cap_amplitude", dna_.scaling.enemyCapAmplitude);
            dna_.scaling.enemyCapRate = s.value("enemy_cap_rate", dna_.scaling.enemyCapRate);
            dna_.scaling.hpMultAmplitude = s.value("hp_mult_amplitude", dna_.scaling.hpMultAmplitude);
            dna_.scaling.hpMultRate = s.value("hp_mult_rate", dna_.scaling.hpMultRate);
            dna_.scaling.speedMultAmplitude = s.value("speed_mult_amplitude", dna_.scaling.speedMultAmplitude);
            dna_.scaling.speedMultRate = s.value("speed_mult_rate", dna_.scaling.speedMultRate);
            dna_.scaling.speedMultCap = s.value("speed_mult_cap", dna_.scaling.speedMultCap);
            dna_.scaling.budgetBase = s.value("budget_base", dna_.scaling.budgetBase);
            dna_.scaling.budgetAmplitude = s.value("budget_amplitude", dna_.scaling.budgetAmplitude);
            dna_.scaling.budgetRate = s.value("budget_rate", dna_.scaling.budgetRate);
            dna_.scaling.levelDurationBase = s.value("level_duration_base", dna_.scaling.levelDurationBase);
            dna_.scaling.levelDurationRate = s.value("level_duration_rate", dna_.scaling.levelDurationRate);
            dna_.scaling.levelDurationFloor = s.value("level_duration_floor", dna_.scaling.levelDurationFloor);
            dna_.scaling.bossInterval = s.value("boss_interval", dna_.scaling.bossInterval);
            dna_.scaling.bossBaseHp = s.value("boss_base_hp", dna_.scaling.bossBaseHp);
            dna_.scaling.bossHpEndMultiplier = s.value("boss_hp_end_multiplier", dna_.scaling.bossHpEndMultiplier);
            dna_.scaling.bossDpsTargetSeconds =
                std::max(0.f, s.value("boss_dps_target_seconds", dna_.scaling.bossDpsTargetSeconds));
            dna_.scaling.bossDpsBlend = std::clamp(s.value("boss_dps_blend", dna_.scaling.bossDpsBlend), 0.f, 1.f);
            dna_.scaling.bossDpsTargetSecondsStart =
                s.value("boss_dps_target_seconds_start", dna_.scaling.bossDpsTargetSecondsStart);
            dna_.scaling.bossDpsBlendStart = s.value("boss_dps_blend_start", dna_.scaling.bossDpsBlendStart);
            dna_.scaling.bossMinKillSeconds = s.value("boss_min_kill_seconds", dna_.scaling.bossMinKillSeconds);
            dna_.scaling.enemyHpDpsBlend =
                std::clamp(s.value("enemy_hp_dps_blend", dna_.scaling.enemyHpDpsBlend), 0.f, 1.f);
            dna_.scaling.enemyHpDpsSeconds = s.value("enemy_hp_dps_seconds", dna_.scaling.enemyHpDpsSeconds);
            dna_.scaling.enemyHpDpsRefHp = s.value("enemy_hp_dps_ref_hp", dna_.scaling.enemyHpDpsRefHp);
            dna_.scaling.enemyHpDpsMaxMult = s.value("enemy_hp_dps_max_mult", dna_.scaling.enemyHpDpsMaxMult);
            dna_.scaling.enemyHpDpsStartLevel = s.value("enemy_hp_dps_start_level", dna_.scaling.enemyHpDpsStartLevel);
            dna_.scaling.enemyHpDpsEndLevel = s.value("enemy_hp_dps_end_level", dna_.scaling.enemyHpDpsEndLevel);
            dna_.scaling.bossScaleCurveExponent =
                s.value("boss_scale_curve_exponent", dna_.scaling.bossScaleCurveExponent);
            dna_.scaling.bossScaleStartLevel = s.value("boss_scale_start_level", dna_.scaling.bossScaleStartLevel);
            dna_.scaling.bossScaleEndLevel = s.value("boss_scale_end_level", dna_.scaling.bossScaleEndLevel);
            dna_.scaling.budgetCap = s.value("budget_cap", dna_.scaling.budgetCap);
            dna_.scaling.rangedBulletSpeedBonus =
                s.value("ranged_bullet_speed_bonus", dna_.scaling.rangedBulletSpeedBonus);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad director/phase_rates/scaling field: " << e.what() << '\n';
        return false;
    }

    const auto positive = [](float v) {
        return std::isfinite(v) && v > 0.f && v <= 100000.f;
    };
    const auto nonnegative = [](float v) {
        return std::isfinite(v) && v >= 0.f && v <= 100000.f;
    };
    const auto& s = dna_.scaling;
    if (!positive(dna_.spawnInterval) || !positive(dna_.pressureSampleSeconds) || !positive(dna_.pressureHigh) ||
        !nonnegative(dna_.pressureLow) || dna_.pressureLow >= dna_.pressureHigh ||
        !positive(dna_.pressureRadiusDiameters) || !positive(dna_.buildSeconds) || !positive(dna_.peakSeconds) ||
        !positive(dna_.restSeconds) || !positive(dna_.bossRecoverySeconds) || !positive(dna_.spawnReactionSeconds) ||
        !positive(s.budgetBase) || !nonnegative(s.budgetAmplitude) || !nonnegative(s.budgetRate) ||
        !positive(s.budgetCap) || s.bossInterval < 1 || s.bossInterval > 1000 || !positive(s.levelDurationBase) ||
        s.levelDurationFloor < 1.f || !positive(s.levelDurationFloor) || !nonnegative(s.levelDurationRate) ||
        s.enemyCapBase < 1 || s.enemyCapAmplitude < 0 || !nonnegative(s.enemyCapRate) ||
        !nonnegative(s.hpMultAmplitude) || !nonnegative(s.hpMultRate) || !nonnegative(s.speedMultAmplitude) ||
        !nonnegative(s.speedMultRate) || !positive(s.speedMultCap) || !positive(s.bossBaseHp) ||
        !positive(s.bossHpEndMultiplier) || !nonnegative(s.bossDpsTargetSeconds) || !nonnegative(s.bossDpsBlend) ||
        s.bossDpsBlend > 1.f || !positive(s.bossMinKillSeconds) || !positive(s.bossScaleCurveExponent) || !nonnegative(s.enemyHpDpsBlend) ||
        !nonnegative(s.enemyHpDpsSeconds) || !positive(s.enemyHpDpsRefHp) || !positive(s.enemyHpDpsMaxMult) ||
        s.enemyHpDpsMaxMult < 1.f || !nonnegative(dna_.earlyEndPct) || dna_.earlyEndPct >= dna_.midEndPct ||
        dna_.midEndPct >= 1.f || !positive(dna_.earlyRate) || !positive(dna_.midRate) ||
        !positive(dna_.lateRateStart) || !positive(dna_.lateRateEnd) || !nonnegative(dna_.bossTriggerPct) ||
        dna_.bossTriggerPct > 1.f || !positive(dna_.bossWarningDuration) || !nonnegative(dna_.annularInnerBuffer) ||
        !nonnegative(dna_.annularOuterExtra) || !nonnegative(dna_.directionalBias) || dna_.directionalBias > 1.f ||
        !positive(dna_.repoDistMult) || dna_.repoCheckInterval < 1) {
        std::cerr << "[DataRegistry] ERROR: invalid director timing, rates or bounds\n";
        return false;
    }

    std::cout << "[DataRegistry] Loaded environment DNA from " << path << '\n';
    return true;
}
