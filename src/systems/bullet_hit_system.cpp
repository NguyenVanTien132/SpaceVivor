#include "systems/bullet_hit_system.hpp"

#include "components/bullet_effects.hpp"
#include "components/boss_abilities.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/hazards.hpp"
#include "components/physics.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/vfx.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "core/xorshift64.hpp"
#include "data/data_registry.hpp"
#include "systems/audio_system.hpp"
#include "systems/ability_effects.hpp"
#include "systems/hazard_system.hpp"
#include "systems/vfx_system.hpp"
#include "systems/upgrade_bonuses.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

static uint64_t s_hitRng = 0xC0FFEE12345678ABULL;

// Flecs try_get<T>() returns const T*; get_mut<T>() adds the component when absent (wrong for optional
// components like PierceData/RicochetData). This helper gives mutable access to an existing component
// without modifying the entity when the component is absent.
template <typename T> static T* getMut(flecs::entity e) {
    return const_cast<T*>(e.try_get<T>());
}

void ResetBulletHitSystemState(uint64_t seed) {
    s_hitRng = seed ? seed : 0xC0FFEE12345678ABULL;
}

static inline float hypot_f(float x, float y) {
    return std::sqrt(x * x + y * y);
}

float EnemyDashDamageMultiplier(bool isBoss, bool isDashing, const EnemyDashDamageReductionData& config) {
    if (!isDashing)
        return 1.f;

    const float reduction = isBoss ? config.bossReduction : config.regularEnemyReduction;
    return 1.f - std::clamp(reduction, 0.f, 1.f);
}

// First contact of a relative movement segment with a circle (including overlap).
bool ProjectileCircleContact(float x, float y, float dx, float dy, float radius, float& t) {
    const float c = x * x + y * y - radius * radius;
    if (c <= 0.f) {
        t = 0.f;
        return true;
    }
    const float a = dx * dx + dy * dy;
    const float b = x * dx + y * dy;
    if (a < 1.e-10f || b >= 0.f)
        return false;
    const float discriminant = b * b - a * c;
    if (discriminant < 0.f)
        return false;
    t = (-b - std::sqrt(discriminant)) / a;
    return t >= 0.f && t <= 1.f;
}

void SnapshotAsteroids(const ProjectileAsteroidQuery& rocks, std::vector<AsteroidSnapshot>& out) {
    out.clear();
    rocks.each([&](flecs::entity rock, const TransformComponent& rp, const HitboxComponent& rh,
                   const AsteroidHazard& data) {
        if (data.integrity <= 0.f || data.breakRemaining > 0.f || data.lifetime <= 0.f)
            return;
        const auto* rm = rock.try_get<MotionSegmentComponent>();
        const bool hasSegment = rm && rm->valid;
        out.push_back({rock.id(), rp.x, rp.y, hasSegment ? rm->x : rp.x, hasSegment ? rm->y : rp.y, rh.radius,
                       hasSegment});
    });
}

void AppendAsteroidContacts(const std::vector<AsteroidSnapshot>& rocks, float sx, float sy, float travelX,
                            float travelY, float radius, bool swept, float fraction,
                            std::vector<ProjectileContact>& contacts) {
    if (rocks.empty())
        return;
    const float minBx = std::min(sx, sx + travelX) - radius, maxBx = std::max(sx, sx + travelX) + radius;
    const float minBy = std::min(sy, sy + travelY) - radius, maxBy = std::max(sy, sy + travelY) + radius;
    for (const AsteroidSnapshot& rock : rocks) {
        const bool moving = swept && rock.hasSegment;
        const float rx = moving ? rock.startX : rock.x, ry = moving ? rock.startY : rock.y;
        const float rdx = moving ? (rock.x - rx) * fraction : 0.f, rdy = moving ? (rock.y - ry) * fraction : 0.f;
        if (maxBx < std::min(rx, rx + rdx) - rock.radius || minBx > std::max(rx, rx + rdx) + rock.radius)
            continue;
        if (maxBy < std::min(ry, ry + rdy) - rock.radius || minBy > std::max(ry, ry + rdy) + rock.radius)
            continue;
        float t;
        if (ProjectileCircleContact(sx - rx, sy - ry, travelX - rdx, travelY - rdy, radius + rock.radius, t))
            contacts.push_back({rock.id, t, sx + travelX * t - rx - rdx * t, sy + travelY * t - ry - rdy * t});
    }
}

void DamageAsteroidProjectile(flecs::entity rock, float damage, float x, float y) {
    auto* data = rock.try_get_mut<AsteroidHazard>();
    if (!data || data->integrity <= 0 || data->breakRemaining > 0 || data->lifetime <= 0)
        return;
    const float dealt = std::max(0.f, damage) * std::clamp(data->projectileDamageMultiplier, 0.f, 1.f);
    data->integrity -= dealt;
    data->impactRemaining = .20f;
    data->impactX = x;
    data->impactY = y;
    const auto& p = rock.get<TransformComponent>();
    const float len = std::max(.001f, std::hypot(x - p.x, y - p.y));
    data->impactNormalX = (x - p.x) / len;
    data->impactNormalY = (y - p.y) / len;
    if (data->integrity <= 0) {
        data->lifetime = 0;
        data->breakRemaining = kAsteroidBreakSeconds;
    }
    // Environmental destruction never awards XP/kills or activates on-kill guns.
    SpawnDamageText(x, y, dealt, 255, 185, 110, false);
}

bool IsEnemyDashing(flecs::entity enemy) {
    if (enemy.has<BossTag>()) {
        const BossAbilitySet* abilities = enemy.try_get<BossAbilitySet>();
        return abilities && abilities->isCharging;
    }

    const AIState* ai = enemy.try_get<AIState>();
    return ai && ai->movementType == AIMovementType::StateMachine && ai->phase == 2;
}

float EnemyDamageTakenMultiplier(flecs::entity enemy) {
    if (!enemy.has<EnemyTag>())
        return 1.f;
    float multiplier = EnemyDashDamageMultiplier(enemy.has<BossTag>(), IsEnemyDashing(enemy),
                                                 gDataRegistry.getEnemyDashDamageReduction());
    if (enemy.has<BossTag>() && IsTimeFrozen(enemy.world()))
        multiplier *= gDataRegistry.getActiveAbilities().timeFreeze.bossDamageTakenMult;
    return multiplier;
}

namespace {

struct CriticalRoll {
    float multiplier = 1.f;
    bool isCritical = false;
};

CriticalRoll RollCriticalHit(flecs::entity bullet) {
    if (const CriticalHitData* critical = bullet.try_get<CriticalHitData>()) {
        if (randF(s_hitRng) < critical->chance)
            return {critical->multiplier, true};
    }
    return {};
}

// A BlackHole Gun bullet opens its hole where it lands, or where it runs out.
void OpenBlackHole(flecs::world& world, flecs::entity bullet, float x, float y, float damage) {
    const BlackHoleBulletData* data = bullet.try_get<BlackHoleBulletData>();
    if (!data)
        return;
    PlayerBlackHoleSpec spec;
    spec.damage = damage * ComputeUpgradeDmgMult();
    spec.perObjectBonus = data->perObjectBonus;
    spec.maxBonus = data->maxBonus;
    spec.sizeScale = data->sizeScale;
    SpawnPlayerBlackHole(world, x, y, spec);
}

// ComputeUpgradeDmgMult() lives in the upgrade_bonuses module (declared in
// systems/upgrade_bonuses.hpp, included above) so both the direct-hit and AOE
// paths call one shared, unit-tested implementation.

// Blast procs can fire many times a second in a dense crowd, so only the first few
// per frame get a ring effect and only the first a sound; damage is never capped.
constexpr int kMaxBlastFxPerFrame = 6;
int sBlastFxThisFrame = 0;

void TriggerAOE(flecs::world& world, float x, float y, float radius, float damage,
                const flecs::query<GameStats>& qPlayerStats, const ProjectileAsteroidQuery& rocks, bool excludeBoss,
                bool damageIsMaxHpFraction, bool isCritical, bool spawnFx = true) {
    static thread_local std::vector<flecs::entity_t> nearby;
    nearby.clear();
    gSpatialHash.query(x, y, radius, nearby);
    float totalDealt = 0.f;
    for (flecs::entity_t eid : nearby) {
        flecs::entity e = world.entity(eid);
        if (!e.is_alive() || !e.has<EnemyTag>() || !e.has<ActiveTag>())
            continue;
        if (excludeBoss && e.has<BossTag>())
            continue;
        const TransformComponent* et = e.try_get<TransformComponent>();
        if (!et)
            continue;
        const HitboxComponent* eh = e.try_get<HitboxComponent>();
        const float reach = radius + (eh ? eh->radius : 0.f);
        const float dx = x - et->x;
        const float dy = y - et->y;
        if (dx * dx + dy * dy > reach * reach)
            continue;
        HPComponent* hp = getMut<HPComponent>(e);
        if (hp && hp->current > 0.f) { // skip corpses already lethally hit this frame
            const float rawDamage = damageIsMaxHpFraction ? hp->max * damage : damage;
            // A max-HP fraction (Decoy) is exact: no dash or other damage-taken scaling.
            float finalDamage = damageIsMaxHpFraction ? rawDamage : rawDamage * EnemyDamageTakenMultiplier(e);
            if (BossDamageCapState* cap = e.try_get_mut<BossDamageCapState>()) {
                const float maxAllowed = hp->max * cap->maxDmgFractionPerSecond;
                const float remaining = std::max(0.f, maxAllowed - cap->damageInWindow);
                finalDamage = std::min(finalDamage, remaining);
                cap->damageInWindow += finalDamage;
            }
            if (finalDamage > 0.f) {
                hp->current -= finalDamage;
                SpawnDamageText(et->x, et->y, finalDamage, 255, 255, 255, isCritical);
                totalDealt += finalDamage;
            }
        }
    }
    if (totalDealt > 0.f) {
        qPlayerStats.each([totalDealt](GameStats& gs) {
            gs.bulletDamage += totalDealt;
            gs.totalDamage += totalDealt;
        });
    }
    rocks.each([&](flecs::entity rock, const TransformComponent& p, const HitboxComponent& hb, AsteroidHazard&) {
        const float reach = radius + hb.radius;
        if ((p.x - x) * (p.x - x) + (p.y - y) * (p.y - y) <= reach * reach)
            DamageAsteroidProjectile(rock, damageIsMaxHpFraction ? 60.f * damage : damage, p.x, p.y);
    });

    if (!spawnFx)
        return;
    world.entity().add<ActiveTag>().add<ExplosionFxTag>().set<TransformComponent>({x, y}).set<ExplosionFx>(
        {0.f, radius, 0.f, 0.4f, 255, 150, 40});
}
} // namespace

void RegisterBulletHitSystem(flecs::world& world) {
    flecs::query<const TransformComponent, const HitboxComponent, BulletComponent> qBullets =
        world.query_builder<const TransformComponent, const HitboxComponent, BulletComponent>()
            .with<BulletTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<GameStats> qPlayerStats = world.query_builder<GameStats>().with<PlayerTag>().with<ActiveTag>().build();
    auto qEnemyMotion = world.query_builder<const TransformComponent, const MotionSegmentComponent>()
                            .with<EnemyTag>()
                            .with<ActiveTag>()
                            .build();
    auto qRocks = world.query_builder<const TransformComponent, const HitboxComponent, AsteroidHazard>()
                      .with<ActiveTag>()
                      .build();
    auto qBossCap = world.query_builder<BossDamageCapState>().with<BossTag>().with<ActiveTag>().build();

    world.system("BulletHitSystem")
        .kind(PhaseCombat)
        .run([&world, qBullets, qPlayerStats, qEnemyMotion, qRocks, qBossCap](flecs::iter& it) {
            const float dt = it.delta_time();
            if (dt <= 0)
                return;
            sBlastFxThisFrame = 0;

            qBossCap.each([dt](BossDamageCapState& cap) {
                cap.windowTimer += dt;
                if (cap.windowTimer >= 1.0f) {
                    cap.windowTimer -= 1.0f;
                    cap.damageInWindow = 0.f;
                }
            });

            static thread_local std::vector<flecs::entity_t> nearby;
            static thread_local std::vector<ProjectileContact> contacts;
            static thread_local std::vector<AsteroidSnapshot> rockSnaps;
            SnapshotAsteroids(qRocks, rockSnaps);

            float maxEnemyTravelSq = 0.f;
            qEnemyMotion.each([&](const TransformComponent& p, const MotionSegmentComponent& m) {
                if (m.valid) {
                    const float dx = p.x - m.x, dy = p.y - m.y;
                    const float d2 = dx * dx + dy * dy;
                    if (d2 > maxEnemyTravelSq)
                        maxEnemyTravelSq = d2;
                }
            });
            const float maxEnemyTravel = maxEnemyTravelSq > 0.f ? std::sqrt(maxEnemyTravelSq) : 0.f;
            const float bulletQueryPad = gDataRegistry.getPhysics().bulletQueryPadding;

            qBullets.each([&](flecs::entity be, const TransformComponent& bt, const HitboxComponent& bhb,
                              BulletComponent& bc) {
                const auto* segment = be.try_get<MotionSegmentComponent>();
                const bool swept = segment && segment->valid;
                const float sx = swept ? segment->x : bt.x;
                const float sy = swept ? segment->y : bt.y;
                const float fraction = dt > 0.f ? std::clamp(bc.lifetime / dt, 0.f, 1.f) : 1.f;
                const float travelX = (bt.x - sx) * fraction, travelY = (bt.y - sy) * fraction;
                const float endX = sx + travelX, endY = sy + travelY;
                bc.lifetime -= dt;

                auto expire = [&]() {
                    if (const AOEData* aoe = be.try_get<AOEData>()) {
                        if (aoe->triggerOnExpiry) {
                            const CriticalRoll critical = RollCriticalHit(be);
                            const bool isDecoyExplosion = be.has<DecoyData>();
                            // Decoy blasts are a pure max-HP fraction: no upgrades, no critical hits.
                            const float aoeDamage =
                                isDecoyExplosion ? aoe->damageMult
                                                 : bc.damage * aoe->damageMult * ComputeUpgradeDmgMult() *
                                                       critical.multiplier;
                            TriggerAOE(world, endX, endY, aoe->radius, aoeDamage, qPlayerStats, qRocks,
                                       /*excludeBoss=*/isDecoyExplosion,
                                       /*damageIsMaxHpFraction=*/isDecoyExplosion,
                                       critical.isCritical && !isDecoyExplosion);
                        }
                    }
                    OpenBlackHole(world, be, endX, endY, bc.damage);
                    gPoolManager.release(be, PoolType::Bullet);
                };
                // Unintegrated bullets preserve the existing spawn/expiry behavior.
                if (bc.lifetime <= 0.f && !swept) {
                    expire();
                    return;
                }

                const bool isDecoy = be.has<DecoyData>();
                using Contact = ProjectileContact;
                contacts.clear();
                if (!isDecoy) {
                    nearby.clear();
                    gSpatialHash.query(sx + travelX * .5f, sy + travelY * .5f,
                                       hypot_f(travelX, travelY) * .5f + bhb.radius + bulletQueryPad +
                                           (swept ? maxEnemyTravel : 0.f),
                                       nearby);

                    for (auto eid : nearby) {
                        auto enemy = world.entity(eid);
                        if (!enemy.is_alive() || !enemy.has<EnemyTag>() || !enemy.has<ActiveTag>())
                            continue;
                        const auto* et = enemy.try_get<TransformComponent>();
                        const auto* eh = enemy.try_get<HitboxComponent>();
                        const auto* hp = enemy.try_get<HPComponent>();
                        if (!et || !eh || !hp || hp->current <= 0.f)
                            continue;
                        const auto* em = enemy.try_get<MotionSegmentComponent>();
                        const bool relative = swept && em && em->valid;
                        const float ex = relative ? em->x : et->x, ey = relative ? em->y : et->y;
                        const float edx = relative ? (et->x - ex) * fraction : 0.f;
                        const float edy = relative ? (et->y - ey) * fraction : 0.f;
                        float t;
                        if (ProjectileCircleContact(sx - ex, sy - ey, travelX - edx, travelY - edy,
                                                    bhb.radius + eh->radius, t))
                            contacts.push_back(
                                {eid, t, sx + travelX * t - ex - edx * t, sy + travelY * t - ey - edy * t});
                    }
                }
                AppendAsteroidContacts(rockSnaps, sx, sy, travelX, travelY, bhb.radius, swept, fraction, contacts);
                if (contacts.size() > 1) {
                    std::sort(contacts.begin(), contacts.end(),
                              [](const Contact& a, const Contact& b) { return a.t == b.t ? a.id < b.id : a.t < b.t; });
                }

                bool pendingAOE = false;
                CriticalRoll pendingAOECritical;
                bool consumed = false;
                float impactX = endX, impactY = endY;

                for (const auto& contact : contacts) {
                    const auto eid = contact.id;
                    if (consumed)
                        break;
                    if (eid == be.id())
                        continue;

                    flecs::entity enemy = be.world().entity(eid);
                    const bool rock = enemy.has<AsteroidHazard>();
                    if (!enemy.is_alive() || (!enemy.has<EnemyTag>() && !rock) || !enemy.has<ActiveTag>())
                        continue;

                    const TransformComponent* et = enemy.try_get<TransformComponent>();
                    const HitboxComponent* eh = enemy.try_get<HitboxComponent>();
                    HPComponent* hp = getMut<HPComponent>(enemy);
                    if (!et || !eh || (!hp && !rock))
                        continue;

                    // Enemy already lethally hit earlier this frame (DeadTag is
                    // added later in combat_system, so ActiveTag is still set).
                    // Skip so overkill bullets pass through instead of wasting a
                    // hit: no duplicate damage, flash, damage text, or impact SFX.
                    if ((!rock && hp->current <= 0.f) || (rock && (enemy.get<AsteroidHazard>().integrity <= 0 ||
                                                                   enemy.get<AsteroidHazard>().breakRemaining > 0)))
                        continue;

                    const float ddx = contact.nx;
                    const float ddy = contact.ny;

                    PierceData* pd = getMut<PierceData>(be);
                    if (pd) {
                        bool alreadyHit = false;
                        for (int i = 0; i < pd->hitCount; ++i) {
                            if (pd->hitSet[i] == eid) {
                                alreadyHit = true;
                                break;
                            }
                        }
                        if (!alreadyHit && pd->hitCount >= PierceData::kMaxTracked)
                            alreadyHit = true;
                        if (alreadyHit)
                            continue;
                    }

                    const CriticalRoll critical = RollCriticalHit(be);
                    impactX = sx + travelX * contact.t;
                    impactY = sy + travelY * contact.t;
                    // A zero-damage decoy still has a small physical impact on rock.
                    float finalDmg = (rock && bc.damage <= 0 ? 8.f : bc.damage) * critical.multiplier;
                    finalDmg *= ComputeUpgradeDmgMult();
                    if (!rock && bc.acceptsMods) {
                        // Distance is measured to the target's edge so large bosses are
                        // not out of reach merely because their centre is far away.
                        finalDmg *= PointBlankDamageMult(hypot_f(et->x - gPlayerX, et->y - gPlayerY) - eh->radius);
                    }
                    const float hitDamage = finalDmg;
                    if (rock)
                        DamageAsteroidProjectile(enemy, finalDmg, impactX, impactY);
                    else {
                        finalDmg *= EnemyDamageTakenMultiplier(enemy);
                        if (BossDamageCapState* cap = enemy.try_get_mut<BossDamageCapState>()) {
                            const float maxAllowed = hp->max * cap->maxDmgFractionPerSecond;
                            const float remaining = std::max(0.f, maxAllowed - cap->damageInWindow);
                            finalDmg = std::min(finalDmg, remaining);
                            cap->damageInWindow += finalDmg;
                        }
                        if (finalDmg > 0.f) {
                            hp->current -= finalDmg;
                            // Crit color + pop scale are resolved inside SpawnDamageText
                            // from vfx_config; here we only forward the crit flag.
                            SpawnDamageText(et->x, et->y, finalDmg, 255, 255, 255, critical.isCritical);
                            qPlayerStats.each([finalDmg](GameStats& gs) {
                                gs.bulletDamage += finalDmg;
                                gs.totalDamage += finalDmg;
                            });
                            EmitAudioEvent(critical.isCritical ? SoundID::kCriticalHit : SoundID::kBulletImpact, 0.6f,
                                           impactX, impactY, 180);
                            if (FlashComponent* flash = getMut<FlashComponent>(enemy))
                                *flash = {0.1f, 0.1f, 255, 60, 60};
                            else
                                enemy.set<FlashComponent>({0.1f, 0.1f, 255, 60, 60});
                        }
                        if (bc.acceptsMods) {
                            // Last use of this enemy's component pointers: slowing it and
                            // detonating a blast below may move it between ECS tables.
                            const float blastX = impactX, blastY = impactY;
                            const bool isBoss = enemy.has<BossTag>();
                            const float frost = FrostSlowMultiplier();
                            if (frost < 1.f && !IsEnemyDashing(enemy)) {
                                const float strength =
                                    isBoss ? 1.f - (1.f - frost) * gDataRegistry.getUpgradeTuning().frostBossFactor
                                           : frost;
                                ApplyPlayerFrostSlow(enemy, gDataRegistry.getUpgradeTuning().frostSeconds, strength);
                            }
                            if (bc.allowsBlast && !be.has<AOEData>()) {
                                const float blastChance = BlastChance();
                                if (blastChance > 0.f && randF(s_hitRng) < blastChance) {
                                    const UpgradeTuningData& tune = gDataRegistry.getUpgradeTuning();
                                    const bool firstFx = sBlastFxThisFrame == 0;
                                    const bool showFx = sBlastFxThisFrame < kMaxBlastFxPerFrame;
                                    ++sBlastFxThisFrame;
                                    if (firstFx)
                                        EmitAudioEvent(SoundID::kExplosion, .45f, blastX, blastY, 70);
                                    TriggerAOE(world, blastX, blastY, tune.blastRadius,
                                               bc.damage * tune.blastDamageMult * ComputeUpgradeDmgMult(), qPlayerStats,
                                               qRocks, /*excludeBoss=*/false,
                                               /*damageIsMaxHpFraction=*/false, /*isCritical=*/false, showFx);
                                }
                            }
                        }
                    }
                    if (rock)
                        EmitAudioEvent(SoundID::kBulletImpact, .6f, impactX, impactY, 180);

                    bool pierceSurvives = false;
                    if (pd) {
                        if (pd->hitCount < PierceData::kMaxTracked)
                            pd->hitSet[pd->hitCount++] = eid;
                        pd->remaining--;
                        if (pd->remaining > 0)
                            pierceSurvives = true;
                    }

                    if (!rock) {
                        if (const RicochetData* r = be.try_get<RicochetData>(); r && r->blastRadius > 0.f) {
                            const bool showFx = sBlastFxThisFrame < kMaxBlastFxPerFrame;
                            ++sBlastFxThisFrame;
                            // The blast hits everything in range, the bounced target included.
                            TriggerAOE(world, impactX, impactY, r->blastRadius,
                                       hitDamage * gDataRegistry.getBulletEffectDefaults().ricochetBlastDamageFraction,
                                       qPlayerStats, qRocks, /*excludeBoss=*/false, /*damageIsMaxHpFraction=*/false,
                                       critical.isCritical, showFx);
                        }
                    }

                    if (RicochetData* rd = getMut<RicochetData>(be)) {
                        const float outLen = hypot_f(ddx, ddy);
                        if (outLen > 0.1f) {
                            rd->remaining--;
                            EmitAudioEvent(SoundID::kRicochetHit, .6f, impactX, impactY, 185);
                            VelocityComponent* bv = getMut<VelocityComponent>(be);
                            if (bv) {
                                float spd = hypot_f(bv->vx, bv->vy);
                                if (spd < 0.1f)
                                    spd = bc.speed;
                                const float newSpd = spd * (1.f + rd->speedMult);
                                bv->vx = ddx / outLen * newSpd;
                                bv->vy = ddy / outLen * newSpd;
                                // Ricochet is an intentional post-movement
                                // velocity rewrite. Treat its reflected vector
                                // as the new motion baseline so next frame's
                                // slow restore cannot resurrect the pre-hit
                                // direction or shrink the bounce repeatedly.
                                HazardMotionState& motion = be.ensure<HazardMotionState>();
                                motion.actualVx = bv->vx;
                                motion.actualVy = bv->vy;
                                motion.slowInputVx = bv->vx;
                                motion.slowInputVy = bv->vy;
                                motion.slowOutputVx = bv->vx;
                                motion.slowOutputVy = bv->vy;
                                motion.appliedForceVx = 0.f;
                                motion.appliedForceVy = 0.f;
                                motion.appliedSlowMultiplier = 1.f;
                                motion.hasAppliedSlow = false;
                                motion.hasActualVelocity = true;
                            }
                            if (rd->remaining <= 0) {
                                consumed = true; // depleted: destroy on this bounce
                            } else {
                                if (swept) {
                                    auto* pos = getMut<TransformComponent>(be);
                                    pos->x = impactX + ddx / outLen * .01f;
                                    pos->y = impactY + ddy / outLen * .01f;
                                }
                                break; // still charged: one ricochet per frame
                            }
                        }
                    }

                    if (be.has<AOEData>()) {
                        pendingAOE = true;
                        pendingAOECritical = critical;
                    }

                    if (pierceSurvives)
                        continue;
                    consumed = true;
                }

                if (!consumed) {
                    if (bc.lifetime <= 0.f)
                        expire();
                    return;
                }

                if (pendingAOE) {
                    EmitAudioEvent(SoundID::kExplosion, .8f, impactX, impactY, 70);
                    const AOEData* aoe = be.try_get<AOEData>();
                    if (aoe) {
                        const bool decoy = be.has<DecoyData>();
                        TriggerAOE(world, impactX, impactY, aoe->radius,
                                   decoy ? aoe->damageMult
                                         : bc.damage * aoe->damageMult * ComputeUpgradeDmgMult() *
                                               pendingAOECritical.multiplier,
                                   qPlayerStats, qRocks, /*excludeBoss=*/decoy, /*damageIsMaxHpFraction=*/decoy,
                                   pendingAOECritical.isCritical && !decoy);
                    }
                }
                OpenBlackHole(world, be, impactX, impactY, bc.damage);
                gPoolManager.release(be, PoolType::Bullet);
            });
        });
}
