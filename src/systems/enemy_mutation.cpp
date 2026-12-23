#include "systems/enemy_mutation.hpp"

#include "core/xorshift64.hpp"
#include "systems/enemy_ai_shared.hpp"

#include <algorithm>

EnemyMutationKind SelectNextEnemyMutation(const EnemyMutationState& state, const BossAbilitiesConfigData& cfg,
                                          uint64_t& rng, uint8_t blockedMask) {
    const bool missingDash = !state.hasDash && !(blockedMask & MutationBit(EnemyMutationKind::Dash));
    const bool missingRanged = !state.hasRanged && !(blockedMask & MutationBit(EnemyMutationKind::Ranged));
    const bool missingStats = state.statStacks == 0 && !(blockedMask & MutationBit(EnemyMutationKind::Stats));
    const int missingCount =
        static_cast<int>(missingDash) + static_cast<int>(missingRanged) + static_cast<int>(missingStats);
    if (missingCount == 0)
        return EnemyMutationKind::Stats;
    if (missingCount == 1) {
        if (missingDash)
            return EnemyMutationKind::Dash;
        if (missingRanged)
            return EnemyMutationKind::Ranged;
        return EnemyMutationKind::Stats;
    }

    float total = 0.f;
    if (missingDash)
        total += std::max(0.f, cfg.mutationDashWeight);
    if (missingRanged)
        total += std::max(0.f, cfg.mutationRangedWeight);
    if (missingStats)
        total += std::max(0.f, cfg.mutationStatsWeight);
    if (total <= 0.f)
        return missingStats ? EnemyMutationKind::Stats
                            : (missingDash ? EnemyMutationKind::Dash : EnemyMutationKind::Ranged);

    float roll = randF(rng) * total;
    if (missingDash) {
        roll -= std::max(0.f, cfg.mutationDashWeight);
        if (roll < 0.f)
            return EnemyMutationKind::Dash;
    }
    if (missingRanged) {
        roll -= std::max(0.f, cfg.mutationRangedWeight);
        if (roll < 0.f)
            return EnemyMutationKind::Ranged;
    }
    return EnemyMutationKind::Stats;
}

bool ApplyEnemyMutation(EnemyMutationKind kind, const BossAbilitiesConfigData& cfg, const EnemyData& hollow,
                        const EnemyData& gamma, EnemyMutationView target) {
    AIState& ai = target.ai;
    EnemyMutationState& state = target.state;
    if (kind == EnemyMutationKind::Dash && !state.hasDash) {
        state.hasDash = true;
        state.appliedMutations++;
        ai.movementType = AIMovementType::StateMachine;
        EnemyAIConfigureHollowFromEnemyData(ai, ai.speed, hollow.dashSpeed, hollow.turnRateNormal, hollow.turnRate);
        // A mutated enemy dashes with the same rhythm as a native Hollow.
        ai.phase0Dur = hollow.phase0Dur;
        ai.phase1Dur = hollow.phase1Dur;
        ai.phase2Dur = hollow.phase2Dur;
        ai.phase = 0;
        ai.timer = 0.f;
        return true;
    }
    if (kind == EnemyMutationKind::Ranged && !state.hasRanged) {
        state.hasRanged = true;
        state.grantedRanged = true;
        state.appliedMutations++;
        ai.fireCooldown = gamma.fireCooldown;
        ai.fireBulletSpeed = gamma.fireBulletSpeed;
        ai.fireBulletDamage = gamma.fireBulletDamage;
        ai.fireBulletLifetime = gamma.fireBulletLifetime;
        ai.fireBulletRadius = gamma.fireBulletRadius;
        ai.fireTelegraphTime = gamma.fireTelegraphTime;
        ai.fireTimer = 0.f;
        ai.telegraphTimer = 0.f;
        return false;
    }
    if (kind == EnemyMutationKind::Stats) {
        if (!state.statsCaptured) {
            state.statsCaptured = true;
            state.baseHpMax = target.hp.max;
            state.baseSpeed = ai.speed;
            state.baseMaxForce = ai.maxForce;
            state.baseNormalMaxForce = ai.normalMaxForce;
            state.baseDashSpeed = ai.dashSpeed;
            state.baseDashMaxForce = ai.dashMaxForce;
            state.baseHitboxRadius = target.hitbox.radius;
        }
        const float previousRatio = target.hp.max > 0.f ? std::clamp(target.hp.current / target.hp.max, 0.f, 1.f) : 1.f;
        ++state.statStacks;
        ++state.appliedMutations;
        const float hpMult = 1.f + cfg.mutationHpBonusPerStack * state.statStacks;
        const float speedMult = 1.f + cfg.mutationSpeedBonusPerStack * state.statStacks;
        const float hitboxMult = 1.f + cfg.mutationHitboxBonusPerStack * state.statStacks;
        target.hp.max = state.baseHpMax * hpMult;
        target.hp.current = target.hp.max * previousRatio;
        ai.speed = state.baseSpeed * speedMult;
        ai.maxForce = state.baseMaxForce * speedMult;
        ai.normalMaxForce = state.baseNormalMaxForce * speedMult;
        ai.dashSpeed = state.baseDashSpeed * speedMult;
        ai.dashMaxForce = state.baseDashMaxForce * speedMult;
        target.hitbox.radius = state.baseHitboxRadius * hitboxMult;
    }
    return false;
}

bool EnemyMutationTint(const EnemyMutationState& state, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (state.appliedMutations <= 0)
        return false;
    if (state.hasDash && state.hasRanged && state.statStacks > 0) {
        r = 225;
        g = 100;
        b = 255;
    } else if (state.hasDash && state.statStacks > 0) {
        r = 255;
        g = 170;
        b = 90;
    } else if (state.hasRanged && state.statStacks > 0) {
        r = 255;
        g = 120;
        b = 220;
    } else if (state.hasDash) {
        r = 100;
        g = 220;
        b = 255;
    } else if (state.hasRanged) {
        r = 230;
        g = 100;
        b = 255;
    } else {
        r = 255;
        g = 210;
        b = 80;
    }
    return true;
}
