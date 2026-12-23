#include "core/spawn_director_model.hpp"

#include <algorithm>

float SpawnPhaseMultiplier(const EnvironmentDNAData& dna, float progress) {
    if (progress < dna.earlyEndPct)
        return dna.earlyRate;
    if (progress < dna.midEndPct)
        return dna.midRate;
    const float denom = 1.f - dna.midEndPct;
    const float t = denom > 1e-6f ? std::min((progress - dna.midEndPct) / denom, 1.f) : 1.f;
    return dna.lateRateStart + (dna.lateRateEnd - dna.lateRateStart) * t;
}

#include <cmath>

int ComputeEnemyCap(const ScalingConfig& cfg, int levelIdx) {
    return static_cast<int>(cfg.enemyCapBase + cfg.enemyCapAmplitude * (1.f - std::exp(-cfg.enemyCapRate * levelIdx)));
}

float ComputeEnemyHpMultiplier(const ScalingConfig& cfg, int levelIdx) {
    return 1.f + cfg.hpMultAmplitude * (1.f - std::exp(-cfg.hpMultRate * levelIdx));
}

float ComputeLinearThreatT(int threatLevel, int startLevel, int endLevel);

float ComputeAdaptiveEnemyHpMultiplier(const ScalingConfig& cfg, int levelIdx, float playerDps) {
    const float legacy = ComputeEnemyHpMultiplier(cfg, levelIdx);
    const float ramp = ComputeLinearThreatT(levelIdx + 1, cfg.enemyHpDpsStartLevel, cfg.enemyHpDpsEndLevel);
    const float blend = std::clamp(cfg.enemyHpDpsBlend, 0.f, 1.f) * ramp;
    if (blend <= 0.f || !(playerDps > 0.f))
        return legacy;
    const float adaptive = std::clamp(cfg.enemyHpDpsSeconds * playerDps / std::max(1.f, cfg.enemyHpDpsRefHp), 1.f,
                                      std::max(1.f, cfg.enemyHpDpsMaxMult));
    return legacy * (1.f - blend) + adaptive * blend;
}

float ComputeEnemySpeedMultiplier(const ScalingConfig& cfg, int levelIdx) {
    return std::min(1.f + cfg.speedMultAmplitude * (1.f - std::exp(-cfg.speedMultRate * levelIdx)), cfg.speedMultCap);
}

float ComputeBudgetRate(const ScalingConfig& cfg, int levelIdx) {
    return cfg.budgetBase + cfg.budgetAmplitude * (1.f - std::exp(-cfg.budgetRate * levelIdx));
}

float ComputeLevelDuration(const ScalingConfig& cfg, int levelIdx) {
    return std::max(cfg.levelDurationFloor, cfg.levelDurationBase * std::exp(-cfg.levelDurationRate * levelIdx));
}

bool IsBossLevel(const ScalingConfig& cfg, int levelIdx) {
    return (levelIdx + 1) > 0 && (levelIdx + 1) % cfg.bossInterval == 0;
}

float ComputeBossScaleT(const ScalingConfig& cfg, int threatLevel) {
    int start = cfg.bossScaleStartLevel;
    int end = cfg.bossScaleEndLevel;
    if (end <= start)
        return (threatLevel >= start) ? 1.f : 0.f;
    float t = (threatLevel - start) / static_cast<float>(end - start);
    t = std::max(0.f, std::min(1.f, t));
    const float exponent = std::max(0.0001f, cfg.bossScaleCurveExponent);
    return std::pow(t, exponent);
}

float ComputeLinearThreatT(int threatLevel, int startLevel, int endLevel) {
    if (endLevel <= startLevel)
        return threatLevel >= startLevel ? 1.f : 0.f;
    const float t = (threatLevel - startLevel) / static_cast<float>(endLevel - startLevel);
    return std::clamp(t, 0.f, 1.f);
}

float ComputeBossHP(const ScalingConfig& cfg, int threatLevel) {
    const float t = ComputeBossScaleT(cfg, threatLevel);
    const float endMultiplier = std::max(1.f, cfg.bossHpEndMultiplier);
    return cfg.bossBaseHp * (1.f + t * (endMultiplier - 1.f));
}

float ComputeBossHPWithPlayerDps(const ScalingConfig& cfg, int threatLevel, float playerDps) {
    const float legacyHp = ComputeBossHP(cfg, threatLevel);
    // Early bosses follow the player's DPS loosely so a fresh run is not punished
    // for the weapons it has not found yet; the late values apply at full scale.
    const float t = ComputeBossScaleT(cfg, threatLevel);
    const float targetStart =
        cfg.bossDpsTargetSecondsStart >= 0.f ? cfg.bossDpsTargetSecondsStart : cfg.bossDpsTargetSeconds;
    const float blendStart = cfg.bossDpsBlendStart >= 0.f ? cfg.bossDpsBlendStart : cfg.bossDpsBlend;
    const float targetSeconds = targetStart + t * (cfg.bossDpsTargetSeconds - targetStart);
    const float dpsTarget = targetSeconds * std::max(0.f, playerDps);
    const float blend = std::clamp(blendStart + t * (cfg.bossDpsBlend - blendStart), 0.f, 1.f);
    return legacyHp * (1.f - blend) + dpsTarget * blend;
}

const float kMinSpawnWeight = 0.01f;

float ComputeSpawnWeight(float baseWeight, float weightDecay, int threatLevel, int unlockLevel) {
    if (!std::isfinite(baseWeight) || !std::isfinite(weightDecay) || baseWeight <= 0.f || weightDecay <= 0.f ||
        weightDecay > 1.f)
        return 0.f;
    const float exponent = static_cast<float>(threatLevel - unlockLevel);
    const float w = baseWeight * std::pow(weightDecay, exponent);
    return std::max(kMinSpawnWeight, w);
}
