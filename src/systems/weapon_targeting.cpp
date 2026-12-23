#include "systems/weapon_targeting.hpp"
#include "core/math_constants.hpp"
#include "data/data_registry.hpp"

#include "core/xorshift64.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <utility>

static inline float hypot_f(float x, float y) {
    return std::sqrt(x * x + y * y);
}

namespace {
bool TargetNearest(float px, float py, const WeaponTargetQuery& q, float& dx, float& dy) {
    float best = FLT_MAX;
    bool found = false;
    const auto& ai = gDataRegistry.getAiConfig();
    q.each([&](const TransformComponent& t, const HitboxComponent& h, const HPComponent& hp) {
        if (hp.current <= 0.f)
            return;
        const float ex = t.x - px;
        const float ey = t.y - py;
        // Distance to the target's edge; large targets (bosses) get a priority discount.
        float edge = std::max(0.f, hypot_f(ex, ey) - h.radius);
        if (h.radius >= ai.largeTargetRadius)
            edge *= ai.largeTargetPriority;
        const float d2 = edge * edge + 1e-4f * (ex * ex + ey * ey);
        if (d2 < best) {
            best = d2;
            dx = ex;
            dy = ey;
            found = true;
        }
    });
    if (!found)
        return false;
    const float d = hypot_f(dx, dy);
    if (d < 0.1f)
        return false;
    dx /= d;
    dy /= d;
    return true;
}

bool TargetRandom(uint64_t& rng, float& dx, float& dy) {
    const float angle = randF(rng) * 2.f * kPI;
    dx = std::cos(angle);
    dy = std::sin(angle);
    return true;
}

bool TargetLineMax(float px, float py, const WeaponTargetQuery& q, float& dx, float& dy) {
    const auto& ai = gDataRegistry.getAiConfig();
    constexpr int kMaxRaycastBins = 256;
    const int N = std::clamp(ai.linemaxRaycastCount, 1, kMaxRaycastBins);
    std::array<float, kMaxRaycastBins> largeCounts{};
    std::array<float, kMaxRaycastBins> smallCounts{};
    std::array<float, kMaxRaycastBins> nearestDistance;
    nearestDistance.fill(FLT_MAX);
    std::array<std::pair<float, float>, kMaxRaycastBins> directions{};
    std::array<float, kMaxRaycastBins> nearestLargeDist;
    nearestLargeDist.fill(FLT_MAX);
    std::array<std::pair<float, float>, kMaxRaycastBins> largeDirections{};
    bool any = false;
    const float largeWeight = ai.linemaxLargeTargetWeight > 0.f ? ai.linemaxLargeTargetWeight : 1.f;
    q.each([&](const TransformComponent& t, const HitboxComponent& h, const HPComponent& hp) {
        if (hp.current <= 0.f)
            return;
        const float ex = t.x - px;
        const float ey = t.y - py;
        const float a = std::atan2(ey, ex);
        const int bin = static_cast<int>((a + kPI) / (2.f * kPI) * N) % N;
        const int index = (bin + N) % N;
        const float distanceSq = ex * ex + ey * ey;
        const bool isLarge = (h.radius >= ai.largeTargetRadius);
        if (isLarge) {
            largeCounts[index] += largeWeight;
            if (distanceSq > 0.0001f && distanceSq < nearestLargeDist[index]) {
                nearestLargeDist[index] = distanceSq;
                largeDirections[index] = {ex, ey};
            }
        } else {
            smallCounts[index] += 1.f;
        }
        if (distanceSq > 0.0001f && distanceSq < nearestDistance[index]) {
            nearestDistance[index] = distanceSq;
            directions[index] = {ex, ey};
        }
        any = true;
    });
    if (!any)
        return false;
    auto isBetter = [&](int a, int b) {
        if (std::abs(largeCounts[a] - largeCounts[b]) > 1e-4f)
            return largeCounts[a] > largeCounts[b];
        return smallCounts[a] > smallCounts[b];
    };
    int best = 0;
    for (int i = 1; i < N; ++i)
        if (isBetter(i, best))
            best = i;
    if (largeCounts[best] <= 0.f && smallCounts[best] <= 0.f)
        return false;
    // Keep the densest angular bucket, but prioritize aiming directly at the boss/large target in it.
    const bool hasLarge = (largeCounts[best] > 0.f && nearestLargeDist[best] != FLT_MAX);
    const float chosenDistSq = hasLarge ? nearestLargeDist[best] : nearestDistance[best];
    const auto& chosenDir = hasLarge ? largeDirections[best] : directions[best];
    if (chosenDistSq == FLT_MAX)
        return false;
    const float distance = std::sqrt(chosenDistSq);
    dx = chosenDir.first / distance;
    dy = chosenDir.second / distance;
    return true;
}

bool TargetReverseDir(float pvx, float pvy, float& dx, float& dy) {
    const float spd = hypot_f(pvx, pvy);
    if (spd < 0.5f)
        return false;
    dx = -pvx / spd;
    dy = -pvy / spd;
    return true;
}

void FallbackDirection(float& dx, float& dy) {
    dx = 0.f;
    dy = -1.f;
}
} // namespace

bool ResolveWeaponTarget(TargetingType targeting, float px, float py, float pvx, float pvy,
                         const WeaponTargetQuery& qEnemies, uint64_t& rng, float& dx, float& dy) {
    bool found = false;
    switch (targeting) {
    case TargetingType::Nearest:
        found = TargetNearest(px, py, qEnemies, dx, dy);
        break;
    case TargetingType::Random:
        found = TargetRandom(rng, dx, dy);
        break;
    case TargetingType::LineMax:
        found = TargetLineMax(px, py, qEnemies, dx, dy);
        break;
    case TargetingType::LineMaxBossFirst: // bosses are resolved by ResolveBossShot first
        found = TargetLineMax(px, py, qEnemies, dx, dy);
        break;
    case TargetingType::ReverseDir:
        found = TargetReverseDir(pvx, pvy, dx, dy);
        break;
    }
    if (!found)
        FallbackDirection(dx, dy);
    return found;
}

bool ResolveBossShot(float px, float py, float bulletSpeed, float shotRange, const BossTargetQuery& qBosses, float& dx,
                     float& dy) {
    float best = FLT_MAX;
    qBosses.each([&](flecs::entity boss, const TransformComponent& t, const HitboxComponent& h, const HPComponent& hp) {
        if (hp.current <= 0.f)
            return;
        const float rx = t.x - px, ry = t.y - py;
        const float d = hypot_f(rx, ry);
        if (d < 0.1f || d - h.radius > shotRange || d >= best)
            return;
        best = d;
        float aimX = rx, aimY = ry;
        if (const auto* v = boss.try_get<VelocityComponent>(); v && bulletSpeed > 0.f) {
            // Smallest t > 0 with |r + v t| = bulletSpeed t.
            const float a = v->vx * v->vx + v->vy * v->vy - bulletSpeed * bulletSpeed;
            const float b = rx * v->vx + ry * v->vy;
            const float c = rx * rx + ry * ry;
            float time = -1.f;
            if (std::abs(a) < 1e-4f) {
                if (b < 0.f)
                    time = -c / (2.f * b);
            } else if (const float disc = b * b - a * c; disc >= 0.f) {
                const float root = std::sqrt(disc);
                const float t1 = (-b - root) / a, t2 = (-b + root) / a;
                time = std::min(t1 > 0.f ? t1 : FLT_MAX, t2 > 0.f ? t2 : FLT_MAX);
                if (time == FLT_MAX)
                    time = -1.f;
            }
            if (time > 0.f) {
                aimX = rx + v->vx * time;
                aimY = ry + v->vy * time;
            }
        }
        const float len = hypot_f(aimX, aimY);
        dx = len > 0.1f ? aimX / len : rx / d;
        dy = len > 0.1f ? aimY / len : ry / d;
    });
    return best != FLT_MAX;
}
