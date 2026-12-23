#pragma once

#include "components/gameplay.hpp"
#include "components/physics.hpp"
#include "components/transform.hpp"

#include <vector>

struct EnemyAISimTarget {
    float ex = 0.f;
    float ey = 0.f;
    float px = 0.f;
    float py = 0.f;
    float pvx = 0.f;
    float pvy = 0.f;
};

struct EnemyAIDecoyTarget {
    float x = 0.f;
    float y = 0.f;
    float vx = 0.f;
    float vy = 0.f;
    float radius = 0.f;
};

EnemyAISimTarget EnemyAISelectTarget(float enemyX, float enemyY, float playerX, float playerY, float playerVx,
                                     float playerVy, const std::vector<EnemyAIDecoyTarget>& decoys);

bool EnemyAIDirectionToTarget(const EnemyAISimTarget& target, float& dirX, float& dirY);

float EnemyAIMaxForceFromTurnRate(float turnRate, float speed);
void EnemyAIConfigureFromEnemyData(AIState& ai, float speed, float turnRate);
void EnemyAIConfigureHollowFromEnemyData(AIState& ai, float approachSpeed, float dashSpeed, float normalTurnRate,
                                         float dashTurnRate);

void EnemyAIApplySteer(VelocityComponent& vel, float desiredVx, float desiredVy, float maxForce, float dt);

void EnemyAIDirectSeekStep(VelocityComponent& vel, const AIState& ai, const EnemyAISimTarget& target, float dt);

void EnemyAIPursuitStep(VelocityComponent& vel, const AIState& ai, const EnemyAISimTarget& target, float dt);

void EnemyAIOffsetFlankingStep(VelocityComponent& vel, const AIState& ai, const EnemyAISimTarget& target, float dt);

void EnemyAIStateMachineStep(VelocityComponent& vel, AIState& ai, const EnemyAISimTarget& target, float dt);
