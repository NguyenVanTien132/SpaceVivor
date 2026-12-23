#include "core/spawn_director.hpp"
#include "spawn_director_internal.hpp"
#include "core/spawn_director_model.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/boss_abilities.hpp"
#include "render/sprite_renderer.hpp"
#include "systems/boss_ability_system.hpp"
#include "systems/enemy_mutation.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/weapon_rules.hpp"
#include "progression/tech_tree.hpp"
#include "core/xorshift64.hpp"

#include <raylib.h>
#include <algorithm>
#include <iostream>

static float calcBossRadius(int threatLevel, const EnemyData& boss, const ScalingConfig& cfg) {
    float t = ComputeBossScaleT(cfg, threatLevel);
    return boss.easySize + t * (boss.hardSize - boss.easySize);
}

static float calcBossSpeed(int threatLevel, const EnemyData& boss, const ScalingConfig& cfg) {
    float t = ComputeBossScaleT(cfg, threatLevel);
    return boss.easySpeed + t * (boss.hardSpeed - boss.easySpeed);
}

float ComputeCurrentPlayerDps(flecs::world& world, const DataRegistry& registry) {
    PlayerWeapons weapons{};
    bool playerFound = false;
    world.query_builder<const PlayerWeapons>().with<PlayerTag>().with<ActiveTag>().build().each(
        [&](const PlayerWeapons& currentWeapons) {
            weapons = currentWeapons;
            playerFound = true;
        });
    if (!playerFound)
        return 0.f;

    // Baseline scaling depends strictly on base weapons + permanent Tech Tree
    // upgrades (Energy Crystals) and weapon family synergy. In-game gem upgrades
    // remain completely independent.
    const float effectiveCdr = std::max(0.1f, gTechTreeBonuses.allCDRMult);
    const float defaultCritMultiplier = registry.getBulletEffectDefaults().critMultiplier;
    float dps = 0.f;
    for (int i = 0; i < weapons.count; ++i) {
        const WeaponInstance& instance = weapons.slots[i];
        if (instance.defId < 0)
            continue;
        const WeaponDef& weapon = registry.getWeapon(instance.defId);
        if (weapon.onKillOnly || weapon.cooldown <= 0.f || weapon.damage <= 0.f)
            continue;

        float critChance = gTechTreeBonuses.critChanceAdd;
        float critMultiplier = defaultCritMultiplier + gTechTreeBonuses.critDamageAdd;
        for (const EffectDef& effect : weapon.effects) {
            if (effect.type != BulletEffectType::CriticalHit)
                continue;
            critChance += effect.p1;
            critMultiplier = effect.p2 + gTechTreeBonuses.critDamageAdd;
            break;
        }
        critChance = std::clamp(critChance, 0.f, 1.f);
        const float expectedCritMult = 1.f + critChance * (critMultiplier - 1.f);
        const float expectedShots =
            static_cast<float>(std::max(0, weapon.bulletCount)) +
            std::clamp(weapon.extraShotChance, 0.f, 1.f) * static_cast<float>(std::max(0, weapon.extraShotCount));
        const int familyId = WeaponFamilyBaseDefId(weapon, registry.getAllWeapons());
        const float familyDamageMult = WeaponFamilyDamageMultiplier(weapons, familyId);
        const float bossDamagePerProjectile =
            WeaponBossDamagePerProjectileMult(weapon, registry.getBulletEffectDefaults().aoeDamageMult);
        const float shotDamage = weapon.damage * gTechTreeBonuses.allDamageMult * familyDamageMult *
                                 expectedCritMult * bossDamagePerProjectile;
        dps += shotDamage * expectedShots / (weapon.cooldown * effectiveCdr);
    }
    return std::max(0.f, dps);
}

void SpawnDirector::doSpawnBoss(int threatLevel) {
    const EnemyData& boss = dataRegistry_->getEnemy("boss");
    float bossRadius = calcBossRadius(threatLevel, boss, dna_.scaling);
    float bossSpeed = calcBossSpeed(threatLevel, boss, dna_.scaling);
    const float playerDps = ComputeCurrentPlayerDps(*world_, *dataRegistry_);
    float bossHP = ComputeBossHPWithPlayerDps(dna_.scaling, threatLevel, playerDps);
    std::cout << "[SpawnDirector] Boss target: TL=" << threatLevel << " playerDPS=" << playerDps << " HP=" << bossHP
              << '\n';
    spawnBossEntity(threatLevel, bossHP, bossRadius, bossSpeed);
}

#ifdef SPACEVIVOR_DEVTOOL
void SpawnDirector::spawnBossForDebug(int threatLevel) {
    if (!world_ || !dataRegistry_)
        return;
    if (!checkBossAlive())
        bossAge_ = 0.f;
    doSpawnBoss(std::max(1, threatLevel));
}
#endif

void SpawnDirector::spawnBossEntity(int threatLevel, float bossHP, float bossRadius, float bossSpeed) {
    const auto& d = dataRegistry_->getEnemy("boss");

    float sx, sy;
    pickSpawnPoint(sx, sy);

    AIState ai;
    ai.movementType = parseMovementType(d.movementType);
    EnemyAIConfigureFromEnemyData(ai, bossSpeed, d.turnRate);

    Color col = EnemyColor(d);

    auto boss = world_->entity()
                    .add<ActiveTag>()
                    .add<EnemyTag>()
                    .add<BossTag>()
                    .set<MotionSegmentComponent>({})
                    .set<TransformComponent>({sx, sy})
                    .set<VelocityComponent>({})
                    .set<HPComponent>({bossHP, bossHP})
                    .set<HitboxComponent>({bossRadius * d.collisionRatio})
                    .set<AIState>(ai)
                    .set<BossDamageCapState>({0.f, 0.f, 1.f / dna_.scaling.bossMinKillSeconds})
                    .set<RenderComponent>({bossRadius, col.r, col.g, col.b, col.a})
                    .set<SpriteComponent>({(uint8_t)SpriteType::Boss});

    AssignBossAbilities(boss, threatLevel);

    // NOTE: SpawnDirectorSystem runs inside the pipeline, so a spawned enemy or boss is a set of
    // deferred commands until the next merge. SpatialHashSystem, later in the same phase, does
    // not see it yet: it enters gSpatialHash on the following step.

    std::cout << "[SpawnDirector] Boss spawned: TL=" << threatLevel << " HP=" << bossHP << " Size=" << bossRadius
              << '\n';
}

bool SpawnDirector::checkBossAlive() const {
    bool alive = false;
    world_->query_builder<>().with<BossTag>().with<ActiveTag>().build().each([&](flecs::entity) { alive = true; });
    return alive;
}

void SpawnDirector::updateMutationField() {
    field_ = MutationFieldState{};
    float chance = 0.f;
    world_->query_builder<const BossAbilitySet>().with<BossTag>().with<ActiveTag>().build().each(
        [&](const BossAbilitySet& abilities) {
            if (!abilities.hasMutationField)
                return;
            // Several carriers stack by strength, not by sum: the strongest wins.
            const float bossChance = std::min(abilities.mutationChanceMax,
                                              abilities.mutationChanceBase + abilities.mutationChanceRamp * bossAge_);
            if (bossChance >= chance) {
                chance = bossChance;
                field_.active = true;
                field_.chance = std::clamp(bossChance, 0.f, 1.f);
                field_.maxRanged = abilities.mutationMaxConcurrentRanged;
                field_.rangedMinThreat = abilities.mutationRangedMinThreat;
            }
        });
    if (!field_.active)
        return;
    world_->query_builder<const EnemyMutationState>().with<EnemyTag>().with<ActiveTag>().build().each(
        [&](const EnemyMutationState& state) {
            if (state.grantedRanged)
                ++field_.activeRanged;
        });
}

bool SpawnDirector::applyFieldMutation(const EnemyData& data, AIState& ai, HPComponent& hp, HitboxComponent& hitbox,
                                       EnemyMutationState& state, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (!field_.active || data.id == "boss" || data.id == "collector")
        return false;
    if (randF(mutationRng_) >= field_.chance)
        return false;

    uint8_t blocked = 0;
    if (threatLevel() < field_.rangedMinThreat || field_.activeRanged >= field_.maxRanged)
        blocked |= MutationBit(EnemyMutationKind::Ranged);
    const BossAbilitiesConfigData& cfg = dataRegistry_->getBossAbilities();
    const EnemyMutationKind kind = SelectNextEnemyMutation(state, cfg, mutationRng_, blocked);
    // Stats always applies, so a blocked draw degrades to a stat mutation
    // instead of leaving the enemy untouched.
    const bool dash = ApplyEnemyMutation(kind, cfg, dataRegistry_->getEnemy("hollow"), dataRegistry_->getEnemy("gamma"),
                                         EnemyMutationView{ai, hp, hitbox, state});
    if (kind == EnemyMutationKind::Ranged)
        ++field_.activeRanged;
    EnemyMutationTint(state, r, g, b);
    return dash;
}

float SpawnDirector::bossDelay(int targetLevel, bool first) const {
    const int previous = first ? 0 : targetLevel - dna_.scaling.bossInterval;
    float seconds = 0.f;
    if (!first)
        seconds += (1.f - dna_.bossTriggerPct) * ComputeLevelDuration(dna_.scaling, previous - 1);
    for (int level = previous + 1; level < targetLevel; ++level)
        seconds += ComputeLevelDuration(dna_.scaling, level - 1);
    return seconds + dna_.bossTriggerPct * ComputeLevelDuration(dna_.scaling, targetLevel - 1);
}
