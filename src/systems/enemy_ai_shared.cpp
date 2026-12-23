#include "systems/enemy_ai_shared.hpp"
#include "data/data_registry.hpp"

#include <algorithm>
#include <cmath>

static inline float hypot_f(float x, float y) {
    return std::sqrt(x * x + y * y);
}

EnemyAISimTarget EnemyAISelectTarget(float enemyX, float enemyY, float playerX, float playerY, float playerVx,
                                     float playerVy, const std::vector<EnemyAIDecoyTarget>& decoys) {
    EnemyAISimTarget target{enemyX, enemyY, playerX, playerY, playerVx, playerVy};
    float bestDecoyDist2 = 1e30f;
    for (const EnemyAIDecoyTarget& decoy : decoys) {
        if (decoy.radius <= 0.f)
            continue;
        const float dx = decoy.x - enemyX;
        const float dy = decoy.y - enemyY;
        const float dist2 = dx * dx + dy * dy;
        if (dist2 <= decoy.radius * decoy.radius && dist2 < bestDecoyDist2) {
            bestDecoyDist2 = dist2;
            target.px = decoy.x;
            target.py = decoy.y;
            target.pvx = decoy.vx;
            target.pvy = decoy.vy;
        }
    }
    return target;
}

bool EnemyAIDirectionToTarget(const EnemyAISimTarget& target, float& dirX, float& dirY) {
    const float dx = target.px - target.ex;
    const float dy = target.py - target.ey;
    const float length = hypot_f(dx, dy);
    if (length <= 0.001f)
        return false;
    dirX = dx / length;
    dirY = dy / length;
    return true;
}

float EnemyAIMaxForceFromTurnRate(float turnRate, float speed) {
    const float scale = gDataRegistry.getAiConfig().turnRateForceScale;
    return std::max(0.f, turnRate) * std::max(0.f, speed) * scale;
}

void EnemyAIConfigureFromEnemyData(AIState& ai, float speed, float turnRate) {
    ai.speed = speed;
    ai.maxForce = EnemyAIMaxForceFromTurnRate(turnRate, speed);
    ai.normalMaxForce = ai.maxForce;
    ai.dashSpeed = speed;
    ai.dashMaxForce = ai.maxForce * gDataRegistry.getAiConfig().directSeekDashForceMult;
}

void EnemyAIConfigureHollowFromEnemyData(AIState& ai, float approachSpeed, float dashSpeed, float normalTurnRate,
                                         float dashTurnRate) {
    ai.speed = approachSpeed;
    ai.maxForce = EnemyAIMaxForceFromTurnRate(normalTurnRate, approachSpeed);
    ai.normalMaxForce = ai.maxForce;
    ai.dashSpeed = dashSpeed > 0.f ? dashSpeed : approachSpeed;
    ai.dashMaxForce = EnemyAIMaxForceFromTurnRate(dashTurnRate, ai.dashSpeed);
}

void EnemyAIApplySteer(VelocityComponent& vel, float desiredVx, float desiredVy, float maxForce, float dt) {
    float steerX = desiredVx - vel.vx;
    float steerY = desiredVy - vel.vy;
    float mag = hypot_f(steerX, steerY);
    float cap = maxForce * dt;
    if (mag > cap && mag > 0.f) {
        steerX = (steerX / mag) * cap;
        steerY = (steerY / mag) * cap;
    }
    vel.vx += steerX;
    vel.vy += steerY;
}

void EnemyAIDirectSeekStep(VelocityComponent& vel, const AIState& ai, const EnemyAISimTarget& target, float dt) {
    const float kMinDist = gDataRegistry.getAiConfig().seekMinDistance;
    float dx = target.px - target.ex;
    float dy = target.py - target.ey;
    float dist = hypot_f(dx, dy);
    if (dist < kMinDist)
        return;

    float desiredVx = (dx / dist) * ai.speed;
    float desiredVy = (dy / dist) * ai.speed;
    EnemyAIApplySteer(vel, desiredVx, desiredVy, ai.maxForce, dt);
}

void EnemyAIPursuitStep(VelocityComponent& vel, const AIState& ai, const EnemyAISimTarget& target, float dt) {
    const float kMinDist = gDataRegistry.getAiConfig().seekMinDistance;
    const float kInterceptMax = gDataRegistry.getAiConfig().pursuitInterceptMaxTime;
    float dx = target.px - target.ex;
    float dy = target.py - target.ey;
    float dist = hypot_f(dx, dy);
    if (dist < kMinDist)
        return;

    float tIntercept = std::min(dist / std::max(ai.speed, kMinDist), kInterceptMax);
    float predX = target.px + target.pvx * tIntercept;
    float predY = target.py + target.pvy * tIntercept;

    float adx = predX - target.ex;
    float ady = predY - target.ey;
    float ad = hypot_f(adx, ady);
    if (ad < kMinDist)
        return;

    float desiredVx = (adx / ad) * ai.speed;
    float desiredVy = (ady / ad) * ai.speed;
    EnemyAIApplySteer(vel, desiredVx, desiredVy, ai.maxForce, dt);
}

void EnemyAIOffsetFlankingStep(VelocityComponent& vel, const AIState& ai, const EnemyAISimTarget& target, float dt) {
    const float kMinDist = gDataRegistry.getAiConfig().seekMinDistance;
    const float kRampDistance = gDataRegistry.getEnemy("gamma").flankSpeedRampDistance;
    float dx = target.px - target.ex;
    float dy = target.py - target.ey;
    float dist = hypot_f(dx, dy);
    if (dist < kMinDist)
        return;

    float desiredVx = 0.f;
    float desiredVy = 0.f;

    if (dist <= ai.attackRange) {
        desiredVx = (dx / dist) * ai.speed;
        desiredVy = (dy / dist) * ai.speed;
    } else {
        float playerSpd = hypot_f(target.pvx, target.pvy);
        if (playerSpd > gDataRegistry.getAiConfig().playerStandstillThreshold) {
            float pdx = target.pvx / playerSpd;
            float pdy = target.pvy / playerSpd;
            float enx = (target.ex - target.px) / dist;
            float eny = (target.ey - target.py) / dist;
            float cross = pdx * eny - pdy * enx;
            float perpX = (cross >= 0.f) ? -pdy : pdy;
            float perpY = (cross >= 0.f) ? pdx : -pdx;

            float flankX = target.px + perpX * ai.flankOffset;
            float flankY = target.py + perpY * ai.flankOffset;
            float flankDx = flankX - target.ex;
            float flankDy = flankY - target.ey;
            float flankDist = hypot_f(flankDx, flankDy);
            if (flankDist >= kMinDist) {
                float speedToUse = (flankDist < kRampDistance) ? (flankDist / kRampDistance) * ai.speed : ai.speed;
                desiredVx = (flankDx / flankDist) * speedToUse;
                desiredVy = (flankDy / flankDist) * speedToUse;
            }
        } else {
            // Player stationary: orbit instead of charging directly
            if (dist > ai.attackRange) {
                float perpX = -(dy / dist);
                float perpY = (dx / dist);
                desiredVx = perpX * ai.speed;
                desiredVy = perpY * ai.speed;
            } else {
                desiredVx = (dx / dist) * ai.speed;
                desiredVy = (dy / dist) * ai.speed;
            }
        }
    }

    EnemyAIApplySteer(vel, desiredVx, desiredVy, ai.maxForce, dt);
}

void EnemyAIStateMachineStep(VelocityComponent& vel, AIState& ai, const EnemyAISimTarget& target, float dt) {
    const float kMinDist = gDataRegistry.getAiConfig().seekMinDistance;
    const EnemyData& hollowData = gDataRegistry.getEnemy("hollow");
    const float kApproachMult = hollowData.phase0ApproachSpeedMult;
    const float kFrictionDecay = hollowData.phase1FrictionDecay;
    const float kInterceptLookahead = hollowData.phase1InterceptLookahead;

    float dx = target.px - target.ex;
    float dy = target.py - target.ey;
    float dist = hypot_f(dx, dy);

    switch (ai.phase) {
    case 0: {
        if (ai.phase0Dur <= 0.f) {
            ai.phase = 1;
            ai.timer = ai.phase1Dur;
            break;
        }
        ai.maxForce = ai.normalMaxForce;
        if (ai.timer <= 0.f)
            ai.timer = ai.phase0Dur;
        if (dist > kMinDist) {
            float approachSpd = ai.speed * kApproachMult;
            float desiredVx = (dx / dist) * approachSpd;
            float desiredVy = (dy / dist) * approachSpd;
            EnemyAIApplySteer(vel, desiredVx, desiredVy, ai.normalMaxForce, dt);
        }
        ai.timer -= dt;
        if (ai.timer <= 0.f) {
            ai.phase = 1;
            ai.timer = ai.phase1Dur;
        }
        break;
    }
    case 1: {
        ai.maxForce = ai.normalMaxForce;
        float friction = std::exp(-kFrictionDecay * dt);
        vel.vx *= friction;
        vel.vy *= friction;
        ai.targetX = target.px + target.pvx * kInterceptLookahead;
        ai.targetY = target.py + target.pvy * kInterceptLookahead;
        ai.timer -= dt;
        if (ai.timer <= 0.f) {
            float tdx = ai.targetX - target.ex;
            float tdy = ai.targetY - target.ey;
            float td = hypot_f(tdx, tdy);
            float dashSpeedToUse = ai.dashSpeed > 0.f ? ai.dashSpeed : ai.speed;
            if (td > kMinDist) {
                vel.vx = (tdx / td) * dashSpeedToUse;
                vel.vy = (tdy / td) * dashSpeedToUse;
            }
            ai.phase = 2;
            ai.timer = ai.phase2Dur;
        }
        break;
    }
    case 2: {
        ai.maxForce = ai.dashMaxForce;
        float dashSpeedToUse = ai.dashSpeed > 0.f ? ai.dashSpeed : ai.speed;
        // Steer toward the locked target position computed in Phase 1, not the
        // player's real-time position — this lets the player dodge by changing
        // direction after the telegraph.
        float dxTarget = ai.targetX - target.ex;
        float dyTarget = ai.targetY - target.ey;
        float distTarget = hypot_f(dxTarget, dyTarget);
        if (distTarget > kMinDist) {
            float desiredVx = (dxTarget / distTarget) * dashSpeedToUse;
            float desiredVy = (dyTarget / distTarget) * dashSpeedToUse;
            EnemyAIApplySteer(vel, desiredVx, desiredVy, ai.dashMaxForce, dt);
        }
        float speed = hypot_f(vel.vx, vel.vy);
        if (speed > kMinDist) {
            vel.vx = (vel.vx / speed) * dashSpeedToUse;
            vel.vy = (vel.vy / speed) * dashSpeedToUse;
        }
        ai.timer -= dt;
        if (ai.timer <= 0.f) {
            vel.vx = 0.f;
            vel.vy = 0.f;
            ai.phase = 0;
            ai.maxForce = ai.normalMaxForce;
            ai.timer = 0.f;
        }
        break;
    }
    default:
        ai.phase = 0;
        ai.maxForce = ai.normalMaxForce;
        ai.timer = 0.f;
        break;
    }
}
