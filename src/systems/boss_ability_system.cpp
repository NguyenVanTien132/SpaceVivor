#include "systems/boss_ability_system.hpp"
#include "systems/devtool_state.hpp"
#include "core/xorshift64.hpp"
#include "core/math_constants.hpp"
#include "components/boss_abilities.hpp"
#include "components/hazards.hpp" // ContactDamageScale for enlarged Beta-footprint minions
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/bullet_effects.hpp"
#include "components/input.hpp"
#include "components/gameplay.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "core/spawn_director_model.hpp" // ComputeEnemyHpMultiplier for minion scaling
#include "data/data_registry.hpp"
#include "systems/ability_effects.hpp"
#include "systems/audio_system.hpp"
#include "systems/hazard_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "render/sprite_renderer.hpp"
#include "components/rendering.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "systems/screen_noise.hpp"
#include "systems/bullet_hit_system.hpp"
#include "components/vfx.hpp"
#include "systems/vfx_system.hpp"

#include <array>
#include <cmath>
#include <algorithm>
#include <vector>
#ifdef _DEBUG
#include <iostream>
#endif

// Loadout draws use their own RNG stream so they never disturb other seeded systems.
static uint64_t s_loadoutRng = 0x6D2B79F5A4C1E3B7ULL;
// Bosses since each skill last appeared; a larger value makes the skill more likely.
static std::array<int, static_cast<size_t>(BossSkill::COUNT)> s_skillStaleness{};
// Spray pattern and bullet-kind rolls, also on a private stream.
static uint64_t s_sprayRng = 0x3C6EF372FE94F82BULL;

void ResetBossAbilitySystemState(uint64_t seed) {
    s_loadoutRng = seed ? seed : 0x6D2B79F5A4C1E3B7ULL;
    s_sprayRng = seed ? seed ^ 0x517CC1B727220A95ULL : 0x3C6EF372FE94F82BULL;
    s_skillStaleness.fill(0);
    GetScreenNoise().reset(seed ^ 0x9E3779B97F4A7C15ULL);
}

static int unlockLevelFor(BossSkill skill, const BossAbilitiesConfigData& cfg) {
    switch (skill) {
    case BossSkill::Charge:
        return cfg.unlockCharge;
    case BossSkill::Spray:
        return cfg.unlockSpray;
    case BossSkill::Summon:
        return cfg.unlockSummon;
    case BossSkill::MutationField:
        return cfg.unlockMutationField;
    case BossSkill::MineRing:
        return cfg.unlockMineRing;
    case BossSkill::Noise:
        return cfg.unlockNoise;
    default:
        return 1 << 20;
    }
}

std::vector<BossSkill> BossSkillPool(int threatLevel, const BossAbilitiesConfigData& cfg) {
    std::vector<BossSkill> pool;
    for (size_t i = 0; i < static_cast<size_t>(BossSkill::COUNT); ++i) {
        const BossSkill skill = static_cast<BossSkill>(i);
        if (threatLevel >= unlockLevelFor(skill, cfg))
            pool.push_back(skill);
    }
    std::stable_sort(pool.begin(), pool.end(),
                     [&](BossSkill a, BossSkill b) { return unlockLevelFor(a, cfg) < unlockLevelFor(b, cfg); });
    return pool;
}

int BossLoadoutSize(int threatLevel, const BossAbilitiesConfigData& cfg) {
    return 1 + (threatLevel >= cfg.loadoutSecondSlotLevel ? 1 : 0) + (threatLevel >= cfg.loadoutThirdSlotLevel ? 1 : 0);
}

static uint8_t drawLoadout(const std::vector<BossSkill>& pool, int slots) {
    uint8_t mask = 0;
    if (static_cast<int>(pool.size()) <= slots) {
        for (BossSkill skill : pool)
            mask |= BossSkillBit(skill);
    } else {
        std::vector<BossSkill> bag = pool;
        for (int pick = 0; pick < slots && !bag.empty(); ++pick) {
            float total = 0.f;
            for (BossSkill skill : bag)
                total += 1.f + static_cast<float>(s_skillStaleness[static_cast<size_t>(skill)]);
            float roll = randF(s_loadoutRng) * total;
            size_t chosen = bag.size() - 1;
            for (size_t i = 0; i < bag.size(); ++i) {
                roll -= 1.f + static_cast<float>(s_skillStaleness[static_cast<size_t>(bag[i])]);
                if (roll < 0.f) {
                    chosen = i;
                    break;
                }
            }
            mask |= BossSkillBit(bag[chosen]);
            bag.erase(bag.begin() + static_cast<std::ptrdiff_t>(chosen));
        }
    }
    for (BossSkill skill : pool) {
        int& staleness = s_skillStaleness[static_cast<size_t>(skill)];
        staleness = (mask & BossSkillBit(skill)) ? 0 : staleness + 1;
    }
    return mask;
}

void AssignBossAbilities(flecs::entity boss, int threatLevel) {
    const auto& cfg = gDataRegistry.getBossAbilities();

    BossAbilitySet bas;
    bas.threatLevel = threatLevel;

    int L = std::max(0, threatLevel - 1);
    const float threatT = ComputeLinearThreatT(threatLevel, 1, cfg.scalingThreatLevelEnd);
    float cdMult = std::max(cfg.scalingCooldownMultFloor, 1.f - cfg.scalingCooldownMultPerLevel * L);
    float dmgMult = std::min(cfg.scalingDamageMultCap, 1.f + cfg.scalingDamageMultPerLevel * L);
    int sprayCount = static_cast<int>(
        std::lround(cfg.bulletSprayCount + threatT * (cfg.scalingSprayCountMax - cfg.bulletSprayCount)));
    int summonCount =
        std::min(cfg.scalingSwarmCountMax, cfg.summonCount + static_cast<int>(cfg.scalingSwarmCountPerLevel * L));

    // Skills unlock by threat level, but each boss carries only a few of the
    // unlocked ones. The first boss always has Charge alone because only Charge
    // is unlocked yet.
    const std::vector<BossSkill> pool = BossSkillPool(threatLevel, cfg);
    uint8_t loadout = drawLoadout(pool, BossLoadoutSize(threatLevel, cfg));
    if (loadout == 0)
        loadout = BossSkillBit(BossSkill::Charge);
    bas.loadoutMask = loadout;
    bas.hasCharge = (loadout & BossSkillBit(BossSkill::Charge)) != 0;
    bas.hasSpray = (loadout & BossSkillBit(BossSkill::Spray)) != 0;
    bas.hasSummon = (loadout & BossSkillBit(BossSkill::Summon)) != 0;
    bas.hasMutationField = (loadout & BossSkillBit(BossSkill::MutationField)) != 0;
    bas.hasMineRing = (loadout & BossSkillBit(BossSkill::MineRing)) != 0;
    bas.hasNoise = (loadout & BossSkillBit(BossSkill::Noise)) != 0;
    bas.castGapLimit = std::max(0.f, cfg.castGapSeconds * (1.0f - cfg.scalingCastGapReduction * threatT));
    bas.castGap = bas.castGapLimit;

    bas.sprayCooldownLimit = cfg.bulletSprayCooldown * cdMult;
    bas.sprayCount = sprayCount;
    bas.sprayLifetime = cfg.bulletSprayLifetime + threatT * (cfg.scalingSprayLifetimeMax - cfg.bulletSprayLifetime);
    bas.sprayDamage = cfg.bulletSprayDamage; // fixed: enemy bullets do not scale with threat

    bas.chargeCooldownLimit = cfg.chargeCooldown * cdMult;
    bas.chargeWarningTime = cfg.chargeWarningTime + threatT * (cfg.scalingChargeWarningMin - cfg.chargeWarningTime);
    bas.chargeDuration = cfg.chargeDuration + threatT * (cfg.scalingChargeDurationMax - cfg.chargeDuration);
    bas.chargeDamage = cfg.chargeDamage * dmgMult;

    bas.summonCooldownLimit = cfg.summonCooldown * cdMult;
    bas.summonCount = summonCount;

    // The field's mutation chance climbs with threat and with how long the
    // boss survives, so killing it quickly limits the number of mutants.
    bas.mutationChanceBase = cfg.mutationChanceBase + threatT * (cfg.mutationChanceBaseMax - cfg.mutationChanceBase);
    bas.mutationChanceRamp = cfg.mutationChanceRampPerSecond;
    bas.mutationChanceMax = cfg.mutationChanceMax;
    bas.mutationMaxConcurrentRanged = cfg.mutationMaxConcurrentRanged;
    bas.mutationRangedMinThreat = cfg.mutationRangedMinThreat;

    // Minions inherit the same enemy HP scaling the SpawnDirector applies, so a
    // late-game summon is not a wave of one-shot fodder.
    const auto& minionBase = gDataRegistry.getEnemy("beta");
    bas.minionHP =
        minionBase.hp * cfg.minionHpMult * ComputeEnemyHpMultiplier(gDataRegistry.getEnvironmentDNA().scaling, L);

    bas.bulletSprayCooldown = bas.sprayCooldownLimit;
    bas.chargeCooldown = bas.chargeCooldownLimit;
    bas.chargeTimer = 0.f;
    bas.chargeDurationTimer = 0.f;
    bas.isCharging = false;
    bas.summonCooldown = bas.summonCooldownLimit;

#ifdef _DEBUG
    std::cout << "[BossAbility] Boss spawned with abilities: "
              << "Spray=" << (bas.hasSpray ? "Y" : "N") << ", "
              << "Charge=" << (bas.hasCharge ? "Y" : "N") << ", "
              << "Summon=" << (bas.hasSummon ? "Y" : "N") << ", "
              << "MutationField=" << (bas.hasMutationField ? "Y" : "N") << "\n";
#endif

    const TransformComponent* bt = boss.try_get<TransformComponent>();
    float bx = bt ? bt->x : 0.f;
    float by = bt ? bt->y : 0.f;
    EmitAudioEvent(SoundID::kBossRoar, 1.f, bx, by, 0);
    // The mutation field is passive, so it announces itself once at spawn.
    if (bas.hasMutationField)
        EmitAudioEvent(SoundID::kBossCorruption, 1.f, bx, by, 0);

    boss.set<BossAbilitySet>(bas);
}

BossMineRingSpec BuildMineRingSpec(int threatLevel, const BossAbilitiesConfigData& cfg) {
    const float t = ComputeLinearThreatT(threatLevel, 1, cfg.scalingThreatLevelEnd);
    BossMineRingSpec ring;
    ring.rings = cfg.mineRingRings; // size and ring count are fixed; only the packing tightens
    ring.margin = cfg.mineRingMargin;
    ring.ringGap = cfg.mineRingGap;
    ring.spacingFactor = cfg.mineRingSpacingFactor + t * (cfg.mineRingSpacingFactorMin - cfg.mineRingSpacingFactor);
    ring.sensorRadius = cfg.mineRingSensorRadius; // per-mine stats do not scale
    ring.lifetime = cfg.mineRingLifetime;
    ring.armingSeconds = cfg.mineRingArming;
    return ring;
}

void SplitChildDirection(float baseX, float baseY, float spread, float sign, float& outX, float& outY) {
    const float x = baseX + (-baseY) * spread * sign;
    const float y = baseY + baseX * spread * sign;
    const float len = std::hypot(x, y);
    outX = len > 1e-6f ? x / len : baseX;
    outY = len > 1e-6f ? y / len : baseY;
}

void SpawnEnemyBullet(float x, float y, float dirX, float dirY, float speed, float radius, float lifetime,
                      float damage, uint8_t colorId, SprayBulletKind kind, bool child) {
    radius *= kEnemyBulletScale;
    flecs::entity b = gPoolManager.acquire(PoolType::Bullet);
    if (!b.is_valid())
        return; // pool exhausted

    // Dedicated enemy-bullet art has its color baked in, so render white; only
    // the generic fallback keeps the flat red tint.
    uint8_t cr = 255, cg = 50, cb = 50, ca = 255;
    if (IsSpriteLoaded(SpriteType::BulletEnemy)) {
        cr = cg = cb = 255;
    }

    // An accelerating bullet leaves slowly and eases up to `speed` (see the spray loop).
    const float launchSpeed =
        kind == SprayBulletKind::Accel ? speed * gDataRegistry.getBossAbilities().accelStartSpeedMult : speed;

    b.remove<BulletTag>();
    b.add<EnemyBulletTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({x, y})
        .set<VelocityComponent>({dirX * launchSpeed, dirY * launchSpeed})
        .set<HitboxComponent>({radius})
        .set<RenderComponent>({radius, cr, cg, cb, ca})
        .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::BulletEnemy), colorId})
        .set<SprayBulletData>({lifetime, damage, kind, child, 0.f, speed});
}

// Chance of one special kind at a threat level: 0 before its unlock, then a linear ramp from
// `base` to `max` that ends at the same level as every other ability scaling.
float SprayKindChance(int threatLevel, int unlockLevel, float base, float max, const BossAbilitiesConfigData& cfg) {
    if (threatLevel < unlockLevel)
        return 0.f;
    return base + (max - base) * ComputeLinearThreatT(threatLevel, unlockLevel, cfg.scalingThreatLevelEnd);
}

// Kind of one spray bullet; all specials share a single roll, the rest are Normal.
static SprayBulletKind rollSprayKind(int threatLevel, const BossAbilitiesConfigData& cfg) {
    const float pSlow = SprayKindChance(threatLevel, cfg.unlockSlowBullet, cfg.slowBulletChance,
                                        cfg.slowBulletChanceMax, cfg);
    const float pSplit = SprayKindChance(threatLevel, cfg.unlockSplitBullet, cfg.splitBulletChance,
                                         cfg.splitBulletChanceMax, cfg);
    const float pAccel = SprayKindChance(threatLevel, cfg.unlockAccelBullet, cfg.accelBulletChance,
                                         cfg.accelBulletChanceMax, cfg);
    const float roll = randF(s_sprayRng);
    if (roll < pSlow)
        return SprayBulletKind::Slow;
    if (roll < pSlow + pSplit)
        return SprayBulletKind::Split;
    if (roll < pSlow + pSplit + pAccel)
        return SprayBulletKind::Accel;
    return SprayBulletKind::Normal;
}

static uint8_t sprayVariant(SprayBulletKind kind) {
    switch (kind) {
    case SprayBulletKind::Slow:
        return kBulletVariantSlow;
    case SprayBulletKind::Split:
        return kBulletVariantSplit;
    case SprayBulletKind::Accel:
        return kBulletVariantAccel;
    default:
        return kBulletVariantSpray;
    }
}

// One fan of `count` bullets spread over `arc` radians around `centerAngle`.
static void emitSprayFan(const TransformComponent& boss, float ringBase, float centerAngle, float arc, int count,
                         float speed, const BossAbilitySet& bas, const BossAbilitiesConfigData& cfg) {
    for (int i = 0; i < count; ++i) {
        const float u = count == 1 ? 0.f : static_cast<float>(i) / static_cast<float>(count - 1) - 0.5f;
        const float angle = centerAngle + u * arc;
        const float dirX = std::cos(angle);
        const float dirY = std::sin(angle);
        const SprayBulletKind kind = rollSprayKind(bas.threatLevel, cfg);
        SpawnEnemyBullet(boss.x + dirX * ringBase, boss.y + dirY * ringBase, dirX, dirY, speed, cfg.bulletSprayRadius,
                         bas.sprayLifetime, bas.sprayDamage, sprayVariant(kind), kind);
    }
}

static void spawnSwarmMinion(float x, float y, float minionHP) {
    const auto& cfg = gDataRegistry.getBossAbilities();
    const auto& d = gDataRegistry.getEnemy(
        "beta"); // uses beta stats with direct-seek AI override (not beta's normal pursuit movement)
    if (d.id.empty())
        return;

    AIState ai;
    ai.movementType = AIMovementType::DirectSeek;
    ai.attackRange = d.attackRange;
    EnemyAIConfigureFromEnemyData(ai, d.speed * cfg.minionSpeedMult, d.turnRate); // make swarm minions fast

    Color col = {230, 80, 255, 255}; // purple color for spawned swarm minions

    auto e = gPoolManager.acquire(PoolType::Enemy);
    if (!e.is_valid())
        return;

    // Summoned enemies keep the full Beta footprint. The ability changes their
    // HP/speed, but does not visually or physically shrink the enemy.
    const float minionRadius = d.hitboxRadius;

    e.add<EnemyTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({x, y})
        .set<VelocityComponent>({})
        .set<HPComponent>({minionHP, minionHP})
        .set<HitboxComponent>({minionRadius})
        .set<AIState>(ai)
        .set<EnemyMutationState>({})
        .set<GemDropWeights>({d.gemWeights[0], d.gemWeights[1], d.gemWeights[2]})
        .set<ContactDamageScale>({1.f})
        .set<RenderComponent>({d.size, (uint8_t)col.r, (uint8_t)col.g, (uint8_t)col.b, (uint8_t)col.a})
        .set<SpriteComponent>({(uint8_t)SpriteType::Beta});
}

void RegisterBossAbilitySystem(flecs::world& world) {

    flecs::query<const TransformComponent, const HitboxComponent, HPComponent, BossAbilitySet> qBoss =
        world.query_builder<const TransformComponent, const HitboxComponent, HPComponent, BossAbilitySet>()
            .with<BossTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, const HitboxComponent, HPComponent, MagnetState, DashState> qPlayer =
        world.query_builder<const TransformComponent, const HitboxComponent, HPComponent, MagnetState, DashState>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, const VelocityComponent, const DecoyData> qDecoy =
        world.query_builder<const TransformComponent, const VelocityComponent, const DecoyData>()
            .with<DecoyEntityTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<TransformComponent, SprayBulletData, const HitboxComponent> qSpray =
        world.query_builder<TransformComponent, SprayBulletData, const HitboxComponent>()
            .with<EnemyBulletTag>()
            .with<ActiveTag>()
            .build();

    world.system("BossAbilitySystem")
        .kind(PhaseCombat)
        .run([qBoss, qPlayer, qDecoy, qSpray](flecs::iter& it) {
            float dt = it.delta_time();
            if (dt <= 0)
                return;

            float px = 0.f;
            float py = 0.f;
            float phbR = 10.f;
            bool playerFound = false;
            qPlayer.each(
                [&](const TransformComponent& pt, const HitboxComponent& phb, HPComponent&, MagnetState&, DashState&) {
                    px = pt.x;
                    py = pt.y;
                    // Apply GhostForm hitbox shrink so it protects vs boss attacks too,
                    // consistent with contact-damage handling in combat_system.
                    phbR = EffectivePlayerHitboxRadius(phb.radius);
                    playerFound = true;
                });

            std::vector<EnemyAIDecoyTarget> decoys;
            qDecoy.each(
                [&](const TransformComponent& position, const VelocityComponent& velocity, const DecoyData& decoy) {
                    decoys.push_back({position.x, position.y, velocity.vx, velocity.vy, decoy.radius});
                });

            bool noiseDriven = false;

            float noiseThreatT = 0.f;

            qBoss.each([&](flecs::entity boss, const TransformComponent& bt, const HitboxComponent& bhb,
                           HPComponent& bhp, BossAbilitySet& bas) {
                if (bhp.current <= 0.f)
                    return;
                if (bas.hasNoise) {
                    noiseDriven = true;
                    const auto& bcfg = gDataRegistry.getBossAbilities();
                    noiseThreatT =
                        std::max(noiseThreatT, ComputeLinearThreatT(bas.threatLevel, 1, bcfg.scalingThreatLevelEnd));
                }
                if (IsFrozenFor(boss) || IsSuppressedFor(boss))
                    return; // casts and charges are blocked; bullets in flight are not

                const auto& bcfg = gDataRegistry.getBossAbilities();
                const EnemyAISimTarget abilityTarget = EnemyAISelectTarget(bt.x, bt.y, px, py, 0.f, 0.f, decoys);

                // Cast scheduling: a cast may only start while no other cast is
                // in progress and the gap after the previous start has elapsed.
                bas.castGap = std::max(0.f, bas.castGap - dt);
                auto canStartCast = [&bas]() {
                    return bas.castGap <= 0.f && !bas.isCharging && bas.chargeTimer <= 0.f;
                };
                auto markCast = [&bas]() {
                    bas.castGap = bas.castGapLimit;
                };

                // --- BulletSpray Ability ---
                if (bas.hasSpray) {
                    float sprayCooldownLimit = bas.sprayCooldownLimit;
                    int sprayCount = bas.sprayCount;

                    bas.bulletSprayCooldown = std::max(0.f, bas.bulletSprayCooldown - dt);
                    if (bas.bulletSprayCooldown <= 0.f && canStartCast()) {
                        markCast();
                        bas.bulletSprayCooldown = sprayCooldownLimit;
                        const float threatT = ComputeLinearThreatT(bas.threatLevel, 1, bcfg.scalingThreatLevelEnd);
                        const float spraySpeed = bcfg.bulletSpraySpeed * (1.0f + bcfg.scalingSpraySpeedBonus * threatT);
                        const float bossHitRatio = std::max(0.25f, gDataRegistry.getEnemy("boss").collisionRatio);
                        const float bossVisR =
                            boss.has<RenderComponent>() ? boss.get<RenderComponent>().size : (bhb.radius / bossHitRatio);
                        const float ringBase = bossVisR * 0.72f;

                        // Aimed at the selected target: one fan, or two narrower fans that
                        // leave a gap on the aim line.
                        float aimX = 1.f, aimY = 0.f;
                        EnemyAIDirectionToTarget(abilityTarget, aimX, aimY);
                        const float aim = std::atan2(aimY, aimX);
                        const float arc = (bcfg.bulletSprayFanDegrees +
                                           threatT * (bcfg.scalingSprayFanDegreesMax - bcfg.bulletSprayFanDegrees)) *
                                          (kPI / 180.f);
                        const bool pincer =
                            bas.threatLevel >= bcfg.unlockSprayPincer && randF(s_sprayRng) < bcfg.sprayPincerChance;
                        if (pincer) {
                            const int perFan = std::max(3, (sprayCount + 1) / 2);
                            const float offset = bcfg.sprayPincerOffsetDegrees * (kPI / 180.f);
                            emitSprayFan(bt, ringBase, aim - offset, arc * 0.5f, perFan, spraySpeed, bas, bcfg);
                            emitSprayFan(bt, ringBase, aim + offset, arc * 0.5f, perFan, spraySpeed, bas, bcfg);
                        } else {
                            emitSprayFan(bt, ringBase, aim, arc, sprayCount, spraySpeed, bas, bcfg);
                        }
                        EmitAudioEvent(SoundID::kBossSpray, 1.f, bt.x, bt.y, 0); // sound effect
                    }
                }

                // --- ChargeAttack Ability ---
                if (bas.hasCharge) {
                    // The heading follows the target through the warning and the dash,
                    // but only as fast as the turn-rate cap allows.
                    if (bas.isCharging || bas.chargeTimer > 0.f) {
                        float wantX = 0.f, wantY = 0.f;
                        if (EnemyAIDirectionToTarget(abilityTarget, wantX, wantY)) {
                            const float heading0 = std::atan2(bas.chargeDirY, bas.chargeDirX);
                            const float diff = std::remainder(std::atan2(wantY, wantX) - heading0, kTwoPi);
                            const float maxStep = bcfg.chargeTurnRate * dt;
                            const float heading = heading0 + std::clamp(diff, -maxStep, maxStep);
                            bas.chargeDirX = std::cos(heading);
                            bas.chargeDirY = std::sin(heading);
                        }
                    }
                    if (bas.isCharging) {
                        // Charge duration timer update
                        bas.chargeDurationTimer -= dt;
                        if (bas.chargeDurationTimer <= 0.f) {
                            bas.isCharging = false;
                            bas.chargeCooldown = bas.chargeCooldownLimit;
                            markCast();
                            boss.set<VelocityComponent>({}); // stop charge velocity
                        }

                        // Instant charge hit detection — only if player entity is valid
                        if (playerFound) {
                            float dx = bt.x - px;
                            float dy = bt.y - py;
                            // Use the boss's actual hitbox radius (already in the query signature)
                            float minR = bhb.radius + phbR;
                            if (dx * dx + dy * dy < minR * minR) {
                                qPlayer.each([&](flecs::entity player, const TransformComponent&,
                                                 const HitboxComponent&, HPComponent& php, MagnetState&,
                                                 DashState& dash) {
                                    if (!gDevToolPlayerInvincible && !dash.iframeActive) {
                                        php.current -= bas.chargeDamage;
                                        EmitAudioEvent(SoundID::kPlayerHit, 1.2f, px, py, 32);
                                        gPlayerHitFlash.trigger();
                                        gScreenShake.trigger(
                                            gDataRegistry.getVFX().bossChargeHitShakeMag,
                                            gDataRegistry.getVFX()
                                                .bossChargeHitShakeDur); // heavier screen shake for boss charge!
                                    }
                                });
                                // End the charge early since it hit the player
                                bas.isCharging = false;
                                bas.chargeCooldown = bas.chargeCooldownLimit;
                                markCast();
                                boss.set<VelocityComponent>({});
                            }
                        } // end playerFound guard
                    } else if (bas.chargeTimer > 0.f) {
                        // Currently telegraphing: freeze boss and countdown telegraph timer
                        bas.chargeTimer -= dt;
                        if (bas.chargeTimer <= 0.f) {
                            // Start charge dash!
                            bas.isCharging = true;
                            bas.chargeDurationTimer = bas.chargeDuration;

                            EmitAudioEvent(SoundID::kBossCharge, 1.f, bt.x, bt.y, 0);
                        }
                    } else {
                        // Countdown normal cooldown
                        bas.chargeCooldown = std::max(0.f, bas.chargeCooldown - dt);
                        if (bas.chargeCooldown <= 0.f && canStartCast()) {
                            markCast();
                            // Lock the selected target when telegraphing begins so
                            // the dash cannot snap to a different target mid-warning.
                            if (!EnemyAIDirectionToTarget(abilityTarget, bas.chargeDirX, bas.chargeDirY)) {
                                bas.chargeDirX = 1.f;
                                bas.chargeDirY = 0.f;
                            }
                            bas.chargeTimer = std::max(bcfg.chargeWarningFloor, bas.chargeWarningTime);
                            EmitAudioEvent(SoundID::kBossWarning, 1.f, bt.x, bt.y, 0);
                        }
                    }
                }

                // --- SummonSwarm Ability ---
                if (bas.hasSummon) {
                    bas.summonCooldown = std::max(0.f, bas.summonCooldown - dt);
                    if (bas.summonCooldown <= 0.f && canStartCast()) {
                        markCast();
                        bas.summonCooldown = bas.summonCooldownLimit;
#ifdef _DEBUG
                        std::cout << "[BossAbility] Summoning Swarm!\n";
#endif

                        EmitAudioEvent(SoundID::kBossSummon, 1.f, bt.x, bt.y, 0);

                        // Spawn a forward-facing cone toward the selected target rather
                        // than surrounding the boss. This makes the summon
                        // readable and turns it into forward pressure.
                        float forwardX = 1.f;
                        float forwardY = 0.f;
                        EnemyAIDirectionToTarget(abilityTarget, forwardX, forwardY);
                        const float rightX = -forwardY;
                        const float rightY = forwardX;
                        const int summonCount = std::max(1, bas.summonCount);
                        const float coneHalfAngle = bcfg.summonConeHalfAngle;
                        for (int i = 0; i < summonCount; ++i) {
                            const float t =
                                summonCount == 1 ? 0.5f : static_cast<float>(i) / static_cast<float>(summonCount - 1);
                            const float angle = -coneHalfAngle + 2.f * coneHalfAngle * t;
                            const float coneX = forwardX * cosf(angle) + rightX * sinf(angle);
                            const float coneY = forwardY * cosf(angle) + rightY * sinf(angle);
                            const float sx = bt.x + coneX * bcfg.swarmSpawnRadius;
                            const float sy = bt.y + coneY * bcfg.swarmSpawnRadius;
                            spawnSwarmMinion(sx, sy, bas.minionHP);
                        }
                    }
                }

                // --- Mine Ring Ability ---
                // One cast per boss, the first time it is down to the trigger fraction of its HP.
                // The mines are Boss-owned, so they never count against the Bomber's mine cap.
                if (bas.hasMineRing && !bas.mineRingDone && playerFound && bhp.max > 0.f &&
                    bhp.current <= bhp.max * bcfg.mineRingTriggerHpFraction) {
                    bas.mineRingRetryTimer = std::max(0.f, bas.mineRingRetryTimer - dt);
                    if (bas.mineRingRetryTimer <= 0.f && canStartCast()) {
                        const BossMineRingSpec ring = BuildMineRingSpec(bas.threatLevel, bcfg);
                        flecs::world w = it.world();
                        if (SpawnBossMineRing(w, boss, px, py, ring) > 0) {
                            markCast();
                            bas.mineRingDone = true;
                            EmitAudioEvent(SoundID::kBossWarning, 1.f, px, py, 0);
                        } else {
                            // Boss mine cap is full: try again shortly.
                            bas.mineRingRetryTimer = bcfg.mineRingRetrySeconds;
                        }
                    }
                }
            });

            // Ticked every frame, not only while a boss lives, so the noise fades
            // out gradually after the last Noise boss dies.
            {
                const auto& nc = gDataRegistry.getBossAbilities();
                // Threat makes the fog denser, bigger, thicker and faster; the centre guard stays fixed.
                const auto byThreat = [&](float base, float max) { return base + (max - base) * noiseThreatT; };
                ScreenNoiseTuning tuning;
                tuning.blendSeconds = nc.noiseBlendSeconds;
                tuning.decaySeconds = nc.noiseDecaySeconds;
                tuning.cloudCount = static_cast<int>(std::lround(byThreat(float(nc.noiseCloudCount), float(nc.noiseCloudCountMax))));
                tuning.diameterMin = nc.noiseDiameterMin;
                tuning.diameterMax = byThreat(nc.noiseDiameterMax, nc.noiseDiameterMaxAtMaxThreat);
                tuning.speed = byThreat(nc.noiseSpeed, nc.noiseSpeedMax);
                tuning.alphaMax = byThreat(nc.noiseAlpha, nc.noiseAlphaMax);
                tuning.lifeMin = nc.noiseLifeMin;
                tuning.lifeMax = nc.noiseLifeMax;
                tuning.safeCoverage = nc.noiseSafeCoverage;
                tuning.safeRadius = nc.noiseSafeRadius;
                GetScreenNoise().update(dt, noiseDriven, tuning);
            }

            auto playerContact = [&](const TransformComponent& p, const HitboxComponent& hb,
                                     const MotionSegmentComponent* m, float fraction, float& time) {
                if (!playerFound)
                    return false;
                const float sx = m && m->valid ? m->x : p.x, sy = m && m->valid ? m->y : p.y;
                return ProjectileCircleContact(sx - px, sy - py, (p.x - sx) * fraction, (p.y - sy) * fraction,
                                               hb.radius + phbR, time);
            };
            // Enemy bullets pass over asteroids; they only ever hit the player.
            const float bulletDt = IsTimeFrozen(it.world()) ? 0.f : dt; // frozen bullets stay in the air
            const auto& sprayCfg = gDataRegistry.getBossAbilities();

            // Children are spawned after the query loop, never while iterating it.
            struct SplitRequest {
                float x, y, dirX, dirY, speed, radius, damage;
            };
            static thread_local std::vector<SplitRequest> splits;
            splits.clear();
            // A Split bullet breaks into two children only when its lifetime ends.
            auto queueSplit = [&](const SprayBulletData& sd, const TransformComponent& at, const HitboxComponent& hb,
                                  const VelocityComponent* v) {
                if (sd.kind != SprayBulletKind::Split || sd.child || !v)
                    return;
                const float speed = std::hypot(v->vx, v->vy);
                if (speed < 1e-3f)
                    return;
                splits.push_back({at.x, at.y, v->vx / speed, v->vy / speed, speed, hb.radius / kEnemyBulletScale,
                                  sd.damage * sprayCfg.splitDamageMult});
            };

            qSpray.each([&](flecs::entity se, TransformComponent& st, SprayBulletData& sd, const HitboxComponent& hb) {
                const float fraction = std::clamp(sd.lifetime / dt, 0.f, 1.f);
                sd.lifetime -= bulletDt;
                sd.age += bulletDt;
                const auto* segment = se.try_get<MotionSegmentComponent>();
                auto* velocity = se.try_get_mut<VelocityComponent>();
                if (sd.lifetime <= 0.f && (!segment || !segment->valid)) {
                    queueSplit(sd, st, hb, velocity);
                    gPoolManager.release(se, PoolType::Bullet);
                    return;
                }

                float playerTime = 2.f;
                if (playerContact(st, hb, segment, fraction, playerTime)) {
                    qPlayer.each([&](flecs::entity player, const TransformComponent& pt, const HitboxComponent&,
                                     HPComponent& php, MagnetState&, DashState& dash) {
                        if (!gDevToolPlayerInvincible && !dash.iframeActive) {
                            php.current -= sd.damage;
                            SpawnDamageText(pt.x, pt.y, sd.damage, 255, 60, 60);
                            EmitAudioEvent(SoundID::kPlayerHit, 1.f, pt.x, pt.y, 32);
                            gPlayerHitFlash.trigger();
                            gScreenShake.trigger(gDataRegistry.getVFX().contactShakeMag,
                                                 gDataRegistry.getVFX().contactShakeDur);
                            if (sd.kind == SprayBulletKind::Slow)
                                ApplyCooldownSlow(player, sprayCfg.slowBulletSeconds, sprayCfg.slowBulletFraction);
                        }
                    });
                    gPoolManager.release(se, PoolType::Bullet);
                    return;
                }
                if (sd.lifetime <= 0) {
                    queueSplit(sd, st, hb, velocity);
                    gPoolManager.release(se, PoolType::Bullet);
                    return;
                }
                // An accelerating bullet eases from its launch speed up to the cruising speed.
                if (sd.kind == SprayBulletKind::Accel && bulletDt > 0.f && velocity) {
                    const float len = std::hypot(velocity->vx, velocity->vy);
                    if (len > 1e-3f) {
                        const float u = std::clamp(sd.age / sprayCfg.accelSeconds, 0.f, 1.f);
                        const float smooth = u * u * (3.f - 2.f * u);
                        const float mult =
                            sprayCfg.accelStartSpeedMult + (sprayCfg.accelEndSpeedMult - sprayCfg.accelStartSpeedMult) * smooth;
                        const float speed = sd.baseSpeed * mult / len;
                        velocity->vx *= speed;
                        velocity->vy *= speed;
                    }
                }
            });

            for (const SplitRequest& s : splits) {
                for (const float sign : {1.f, -1.f}) {
                    const float spread = sprayCfg.splitSpreadMin +
                                         (sprayCfg.splitSpreadMax - sprayCfg.splitSpreadMin) * randF(s_sprayRng);
                    float dirX, dirY;
                    SplitChildDirection(s.dirX, s.dirY, spread, sign, dirX, dirY);
                    SpawnEnemyBullet(s.x, s.y, dirX, dirY, s.speed, s.radius * sprayCfg.splitChildRadiusMult,
                                     sprayCfg.splitChildLifetime, s.damage, kBulletVariantChild,
                                     SprayBulletKind::Normal, true);
                }
                EmitAudioEvent(SoundID::kBulletImpact, .4f, s.x, s.y, 180);
            }
        });
}
