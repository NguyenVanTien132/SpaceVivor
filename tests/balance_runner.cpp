// No window, keyboard/mouse injection, save loading or progression writes.
// Uses InitECSWorld and all production combat/movement/reward systems.
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "core/spawn_director.hpp"
#include "data/data_registry.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/input.hpp"
#include "components/rendering.hpp"
#include "components/player_ship.hpp"
#include "components/meta_progression.hpp"
#include "components/upgrades.hpp"
#include "components/vfx.hpp"
#include "components/hazards.hpp"
#include "components/special_enemies.hpp"
#include "components/tags.hpp"
#include "systems/combat_system.hpp"
#include "systems/bullet_factory.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/boss_ability_system.hpp"
#include "systems/upgrade_hud_system.hpp"
#include "systems/hazard_system.hpp"
#include "systems/weapon_system.hpp"
#include "systems/weapon_rules.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_system.hpp"
#include "systems/vfx_cue.hpp"
#include "systems/audio_system.hpp"
#include "render/sprite_renderer.hpp"
#include "render/camera_state.hpp"
#include "progression/tech_tree.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>

TechTreeBonusState gTechTreeBonuses;
void RegisterInputSystem(flecs::world&) {}
void RegisterRenderSystem(flecs::world&) {}
void RegisterDebugSystem(flecs::world&) {}
void RegisterAudioSystem(flecs::world&) {}
bool IsSpriteLoaded(SpriteType) {
    return false;
}
static std::map<SoundId, int> audioCounts;
void EmitAudioEvent(SoundId id, float, float, float, uint8_t) {
    ++audioCounts[id];
}

using Json = nlohmann::json;
#include "balance_probe.hpp"
#include "director_probe.hpp"
#include "director_regressions.hpp"
#include "presentation_regressions.hpp"
#include "pipeline_regressions.hpp"
int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::string(argv[1]) == "--director-regressions")
            return RunDirectorRegressions();
        if (argc > 1 && std::string(argv[1]) == "--presentation-regressions")
            return RunPresentationRegressions();
        if (argc > 1 && std::string(argv[1]) == "--pipeline-regressions")
            return RunPipelineRegressions();
        if (argc > 1 && std::string(argv[1]) == "--probe")
            return RunStatProbeBatch(argc, argv);
        if (argc > 1 && std::string(argv[1]) == "--director-probe")
            return RunDirectorProbeBatch(argc, argv);
        // positional CLI: output.json seed seconds ship(0/2/3) policy data-dir profile
        if (argc < 2)
            throw std::runtime_error(
                "usage: spacevivor_balance output.json [seed=1] [seconds=600] [ship=0|2|3] "
                "[slow|regular|optimal|aware|expert|skilled|casual|idle|<skill>_<mindset>] [data-dir=data/] [fresh|mid|max|stress]");
        const std::string output = argv[1];
        const uint64_t seed = argc > 2 ? std::stoull(argv[2]) : 1;
        const float seconds = argc > 3 ? std::stof(argv[3]) : 600.f;
        const int shipId = argc > 4 ? std::stoi(argv[4]) : 0;
        const std::string policy = argc > 5 ? argv[5] : "regular";
        const std::string profile = argc > 7 ? argv[7] : "fresh";
        if (!seed || seconds <= 0.f || seconds > 3600.f || (shipId != 0 && shipId != 2 && shipId != 3))
            throw std::runtime_error("invalid seed/duration/ship/policy");
        const std::string dataDir = argc > 6 ? argv[6] : "data/";
        gDataRegistry.loadAll(dataDir);
        if (!gDataRegistry.isLoaded())
            throw std::runtime_error("data load failed");
        ResetUpgradeBonuses();
        ResetCombatSystemState(seed ^ 0xE7037ED1A0B428DBULL);
        ResetBulletHitSystemState(seed ^ 0x8EBC6AF09C88C6E3ULL);
        ResetBulletFactoryState(seed ^ 0x5A17D3C0B91E44F7ULL);
        ResetBossAbilitySystemState(seed ^ 0x589965CC75374CC3ULL);
        ResetUpgradeRNG(seed ^ 0x1D8E4E27C47D124FULL);
        ResetVFXSystemState();
        gUpgradeHUDIsActive = false;
        const auto& pd = gDataRegistry.getPlayer();
        const auto& ship = GetPlayerShipDefinition(static_cast<PlayerShipId>(shipId));
        PlayerTechTree tree{};
        if (profile == "stress" || profile == "max") {
            for (int i = 0; i < PlayerTechTree::kCount; ++i)
                tree.levels[i] = kBranchDefs[i].maxLevel;
        } else if (profile == "mid") {
            for (int i = 0; i < PlayerTechTree::kCount; ++i)
                tree.levels[i] = kBranchDefs[i].maxLevel / 2;
        }
        buildTechTreeBonuses(tree);
        const auto& cam = gDataRegistry.getCamera();
        gCameraState.baseWidth = cam.baseWidth;
        gCameraState.baseHeight = cam.baseHeight;
        gCameraState.followSpeed = cam.followSpeed;
        gCameraState.camera.zoom = cam.zoom;
        gCameraState.camera.target = {0, 0};
        gSpatialHash.reset(gDataRegistry.getPhysics().spatialHashCellSize);
        flecs::world world;
        InitECSWorld(world);
        gSpawnDirector.init(&world, gDataRegistry.getEnvironmentDNA(), &gDataRegistry, &gCameraState, &gBossIncoming,
                            seed);
        ResetHazardsForNewRun(world, seed ^ 0x7A4D9E31C2865B0FULL);
        PlayerWeapons weapons{};
        const char* forcedWeaponEnv = std::getenv("BALANCE_WEAPON");
        const int starterDefId = (forcedWeaponEnv && *forcedWeaponEnv) ? std::atoi(forcedWeaponEnv) : ship.starterWeaponDefId;
        GiveWeapon(weapons, starterDefId);
        UpgradeHUDState hud{};
        hud.nextThresholdXP = calcUpgradeThresholdPower(1, pd.levelXpBase, pd.levelXpExponent);
        auto player = world.entity("Player")
                          .add<PlayerTag>()
                          .add<ActiveTag>()
                          .set<TransformComponent>({0, 0})
                          .set<VelocityComponent>({})
                          .set<HPComponent>({ship.baseHp * gTechTreeBonuses.maxHPMult, ship.baseHp * gTechTreeBonuses.maxHPMult})
                          .set<HitboxComponent>({ship.hitboxRadius})
                          .set<PlayerStats>({ship.baseSpeed * gTechTreeBonuses.moveSpeedMult, pd.magnetRadius * gTechTreeBonuses.magnetRadiusMult, pd.acceleration, pd.drag})
                          .set<DashState>({ship.dashSpeed, ship.dashDuration, ship.dashCooldown, ship.iframeDuration, 0, 0, 0,
                                           0, -1, false, false})
                          .set<MagnetState>({pd.magnetRadius * gTechTreeBonuses.magnetRadiusMult, true})
                          .set<RenderComponent>({pd.visualSize, ship.tintR, ship.tintG, ship.tintB, 255})
                          .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::Player)})
                          .set<PlayerShipSelection>({ship.id})
                          .set<PlayerAbilityState>({})
                          .set<GameStats>({})
                          .set<InputComponent>({})
                          .set<PlayerWeapons>(weapons)
                          .set<UpgradeHUDState>(hud)
                          .set<PlayerUpgrades>({})
                          .set<WeaponQueueState>({})
                          .set<ResultScreenState>({})
                          .set<MetaProgressionData>({});
        SetActiveShipPassive(ship.id);
        if (profile == "stress") {
            auto meta = player.get<MetaProgressionData>();
            for (const auto& w : gDataRegistry.getAllWeapons())
                if (w.id < 20)
                    meta.unlockedWeapons.push_back(w.key);
            player.set<MetaProgressionData>(meta);
            auto pw = player.get<PlayerWeapons>();
            // All eight families, including on-kill, ricochet, decoy and black hole. Fill
            // the inventory and add overflow without changing production rules.
            for (int id : {0, 1, 2, 3, 4, 5, 6, 7})
                for (int i = 0; i < 3; ++i)
                    GiveWeapon(pw, id);
            while (pw.count < kMaxWeaponSlots)
                GiveWeapon(pw, 0);
            for (int i = 0; i < 12; ++i)
                for (int id : {0, 1, 2, 3, 4, 5, 6, 7})
                    GiveWeapon(pw, id);
            player.set<PlayerWeapons>(pw);
            PlayerUpgrades ug{};
            for (auto id : {UpgradeID::AllCDR, UpgradeID::DashCDR, UpgradeID::GhostForm})
                ug.stacks[int(id)] = static_cast<uint8_t>(EffectiveUpgradeStackCap(id));
            ug.stacks[int(UpgradeID::AllDMG)] = 6;
            ug.stacks[int(UpgradeID::RageCore)] = 4;
            ug.stacks[int(UpgradeID::WeaponSynergy)] = 4;
            ug.stacks[int(UpgradeID::Revive)] = 1;
            player.set<PlayerUpgrades>(ug);
            RecomputeUpgradeBonuses(ug);
            player.set<HPComponent>({pd.hp * gTechTreeBonuses.maxHPMult, pd.hp * gTechTreeBonuses.maxHPMult});
            auto ps = player.get<PlayerStats>();
            ps.speed *= gTechTreeBonuses.moveSpeedMult;
            player.set<PlayerStats>(ps);
            player.set<MagnetState>({pd.magnetRadius * gTechTreeBonuses.magnetRadiusMult, true});
        }
        // BALANCE_START_STACKS="<UpgradeID>:<stacks>,..." starts the run with those cards
        // already held, so card values can be compared at equal stack counts.
        if (const char* startStacks = std::getenv("BALANCE_START_STACKS")) {
            PlayerUpgrades ug = player.get<PlayerUpgrades>();
            std::string spec(startStacks);
            size_t pos = 0;
            while (pos < spec.size()) {
                size_t end = spec.find(',', pos);
                if (end == std::string::npos)
                    end = spec.size();
                const std::string item = spec.substr(pos, end - pos);
                const size_t colon = item.find(':');
                if (colon != std::string::npos) {
                    const int id = std::atoi(item.substr(0, colon).c_str());
                    const int count = std::atoi(item.substr(colon + 1).c_str());
                    if (id >= 0 && id < kUpgradeCount)
                        ug.stacks[id] = static_cast<uint8_t>(
                            std::clamp(count, 0, EffectiveUpgradeStackCap(static_cast<UpgradeID>(id))));
                }
                pos = end + 1;
            }
            player.set<PlayerUpgrades>(ug);
            RecomputeUpgradeBonuses(ug);
        }
        auto enemies = world.query_builder<const TransformComponent, const HPComponent>()
                           .with<EnemyTag>()
                           .with<ActiveTag>()
                           .build();
        auto bullets = world.query_builder<>().with<BulletTag>().with<ActiveTag>().build();

        auto texts = world.query_builder<>().with<DamageTextTag>().with<ActiveTag>().build();
        auto gems = world.query_builder<const TransformComponent>().with<GemTag>().with<ActiveTag>().build();
        auto drops = world.query_builder<const TransformComponent, const WeaponPickupData>()
                         .with<WeaponEntityTag>()
                         .with<ActiveTag>()
                         .build();
        auto health = world.query_builder<const TransformComponent>().with<HealthPickupTag>().with<ActiveTag>().build();
        auto bosses = world.query_builder<const TransformComponent, const HPComponent>().with<BossTag>().with<ActiveTag>().build();
        auto hazards = world.query_builder<const TransformComponent>().with<HazardTag>().with<ActiveTag>().build();
        auto enemyBullets =
            world.query_builder<const TransformComponent>().with<EnemyBulletTag>().with<ActiveTag>().build();
        Json samples = Json::array(), bossRecords = Json::array(), upgradeTimes = Json::array(),
             pickupTimes = Json::array();
        std::map<flecs::entity_t, std::pair<float, float>> bossStarts;
        int peakEnemies = 0, peakBullets = 0, peakVfxCues = 0, peakTexts = 0;
        int prevUpgrades = 0, prevCards = 1;
        double damageTaken = 0;
        InputComponent input{};
        float t = 0;
        int frames = 0;
        double cpuMs = 0;
        const float dt = 1.f / 60.f;

        enum class Mindset { Greedy, Balanced, Fearful };
        Mindset mindset = Mindset::Balanced;
        if (policy.find("greedy") != std::string::npos)
            mindset = Mindset::Greedy;
        else if (policy.find("fearful") != std::string::npos)
            mindset = Mindset::Fearful;

        enum class SkillTier { Novice, Regular, Expert };
        SkillTier skillTier = SkillTier::Regular;
        if (policy.find("novice") != std::string::npos || policy == "casual" || policy == "slow")
            skillTier = SkillTier::Novice;
        else if (policy.find("expert") != std::string::npos || policy == "optimal")
            skillTier = SkillTier::Expert;
        else if (policy.find("regular") != std::string::npos || policy == "skilled" || policy == "aware")
            skillTier = SkillTier::Regular;

        // Human-limits model for the trajectory-prediction bots (expert = upper bound, perfect info).
        struct Skill {
            int react;
            float visX, visY, velNoise, missStatic, missBullet, abilityUse, dashEager;
            float dodgeMargin;
            float targetWeightMult;
        };
        const bool predictive = policy != "idle";
        Skill skill{};
        if (skillTier == SkillTier::Novice) {
            skill = Skill{26, 820.f, 500.f, .38f, .30f, .18f, .45f, 1.6f, 70.f, 1.0f};
        } else if (skillTier == SkillTier::Regular) {
            skill = Skill{14, 1000.f, 650.f, .20f, .12f, .08f, .80f, 1.1f, 70.f, 1.0f};
        } else { // Expert
            skill = Skill{6, 1100.f, 1100.f, .02f, 0.f, 0.f, .95f, 1.0f, 70.f, 1.0f};
        }

        // Apply Mindset modulations:
        if (mindset == Mindset::Greedy) {
            skill.dodgeMargin = 45.f; // tighter margin, weaves through dense zones
            skill.targetWeightMult = 2.4f; // high pull toward pickups / boss
        } else if (mindset == Mindset::Fearful) {
            skill.dodgeMargin = 110.f; // very wide safety margin, strictly avoids danger
            skill.targetWeightMult = 0.4f; // low target pull, only collects when fully safe
        } else { // Balanced
            skill.dodgeMargin = 70.f;
            skill.targetWeightMult = 1.0f;
        }

        std::mt19937_64 skillRng(seed * 0x9E3779B97F4A7C15ULL + 17);
        auto skillRand = [&]() {
            return float(skillRng() >> 11) * (1.f / 9007199254740992.f);
        };
        // ---- expert policy support: moving bodies for trajectory prediction ----
        struct Body {
            float x, y, vx, vy, r, w;
        };
        auto enemyBodies =
            world.query_builder<const TransformComponent, const VelocityComponent, const HitboxComponent>()
                .with<EnemyTag>()
                .with<ActiveTag>()
                .build();
        auto bulletBodies =
            world.query_builder<const TransformComponent>().with<EnemyBulletTag>().with<ActiveTag>().build();
        auto hazardBodies = world.query_builder<const TransformComponent, const HitboxComponent>()
                                .with<HazardTag>()
                                .with<ActiveTag>()
                                .build();
        std::array<double, 6> damageBySource{}; // contact, enemy_bullet, hazard, special_enemy, boss_touch, other
        std::vector<std::array<double, 6>> damageByMinute; // same categories, per elapsed minute
        Json lossHist = Json::object();
        std::vector<Json> lastLosses;
        std::vector<Body> threats;
        std::vector<Body> statics;
        auto expertSteer = [&](const TransformComponent& pt, float tx, float ty, bool haveTarget, float targetWeight) {
            const auto pv = player.get<VelocityComponent>();
            const float pr = pd.hitboxRadius;
            threats.clear();
            statics.clear();
            enemyBodies.each([&](flecs::entity e, const TransformComponent& p, const VelocityComponent& v,
                                 const HitboxComponent& h) {
                if (std::abs(p.x - pt.x) > skill.visX || std::abs(p.y - pt.y) > skill.visY)
                    return;
                const bool isBoss = e.has<BossTag>();
                const float nz = 1.f + skill.velNoise * (skillRand() * 2.f - 1.f);
                if (const auto* sp = e.try_get<SpecialEnemyState>()) {
                    if (sp->armed)
                        return;
                }
                threats.push_back({p.x, p.y, v.vx * nz, v.vy * nz, h.radius + (isBoss ? 25.f : 0.f), 1.f});
            });
            bulletBodies.each([&](flecs::entity e, const TransformComponent& p) {
                if (std::abs(p.x - pt.x) > skill.visX || std::abs(p.y - pt.y) > skill.visY)
                    return;
                if (skill.missBullet > 0.f && skillRand() < skill.missBullet)
                    return;
                float vx = 0, vy = 0, r = 14.f;
                if (const auto* v = e.try_get<VelocityComponent>()) {
                    vx = v->vx;
                    vy = v->vy;
                }
                if (const auto* h = e.try_get<HitboxComponent>())
                    r = h->radius;
                threats.push_back({p.x, p.y, vx, vy, r + 14.f, 1.6f});
            });
            hazardBodies.each([&](flecs::entity e, const TransformComponent& p, const HitboxComponent& h) {
                float r = h.radius + 30.f, vx = 0, vy = 0;
                if (const auto* b = e.try_get<BlackHoleHazard>()) {
                    if (b->phase == BlackHolePhase::Exploded || b->owner == HazardOwner::Player)
                        return;
                    r = (b->phase == BlackHolePhase::Warning ? b->blastRadius : b->maximumPullRadius * 0.7f) + 50.f;
                } else if (const auto* m = e.try_get<MineHazard>()) {
                    if (m->owner == HazardOwner::Player || m->detonated)
                        return;
                    r = (m->triggered ? m->blastRadius : m->sensorRadius * 0.8f) + 30.f;
                } else if (const auto* a = e.try_get<AsteroidHazard>()) {
                    if (a->integrity <= 0 || a->breakRemaining > 0)
                        return;
                    if (const auto* v = e.try_get<VelocityComponent>()) {
                        vx = v->vx;
                        vy = v->vy;
                    }
                }
                if (std::hypot(p.x - pt.x, p.y - pt.y) > r + 900.f)
                    return;
                if (skill.missStatic > 0.f && skillRand() < skill.missStatic)
                    return;
                statics.push_back({p.x, p.y, vx, vy, r, 1.2f});
            });
            if (const auto* sw = world.try_get<SpecialEnemyWorld>()) {
                for (const auto& b : sw->bombs) {
                    if (b.exploded)
                        continue;
                    if (std::hypot(b.x - pt.x, b.y - pt.y) > b.radius + 900.f)
                        continue;
                    if (skill.missStatic > 0.f && skillRand() < skill.missStatic)
                        continue;
                    statics.push_back({b.x, b.y, 0, 0, b.radius + 20.f, 2.f});
                }
                for (const auto& tr : sw->trails) {
                    if (tr.age >= tr.lifetime)
                        continue;
                    const float len = std::hypot(tr.x2 - tr.x1, tr.y2 - tr.y1);
                    const int n = std::max(1, int(len / (tr.radius + 8.f)));
                    for (int i = 0; i <= n; ++i) {
                        const float f = n ? float(i) / n : 0.f, x = tr.x1 + (tr.x2 - tr.x1) * f,
                                    y = tr.y1 + (tr.y2 - tr.y1) * f;
                        if (std::hypot(x - pt.x, y - pt.y) < 700.f &&
                            !(skill.missStatic > 0.f && skillRand() < skill.missStatic * .5f))
                            statics.push_back({x, y, 0, 0, tr.radius + 10.f, .8f});
                    }
                }
            }
            const auto dashState = player.get<DashState>();
            const float dashSpeed = dashState.dashSpeed;
            auto danger = [&](float ux, float uy, float spd, const float* times, int nt, float margin, float& contact) {
                float total = 0.f;
                contact = 0.f;
                for (int k = 0; k < nt; ++k) {
                    const float t = times[k];
                    const float travel = spd * (t - 0.1f);
                    const float cx = pt.x + ux * std::max(0.f, travel), cy = pt.y + uy * std::max(0.f, travel);
                    const float tw = 1.f / (0.6f + t);
                    for (const auto& b : threats) {
                        const float bx = b.x + b.vx * t, by = b.y + b.vy * t;
                        const float d = std::hypot(cx - bx, cy - by) - (b.r + pr);
                        if (d < margin) {
                            const float f = (margin - d) / margin;
                            total += f * f * b.w * tw;
                        }
                        if (d < 0.f && t <= 0.35f)
                            contact += b.w;
                    }
                    for (const auto& b : statics) {
                        const float bx = b.x + b.vx * t, by = b.y + b.vy * t;
                        const float d = std::hypot(cx - bx, cy - by) - (b.r + pr);
                        if (d < 20.f) {
                            const float f = (20.f - d) / 20.f;
                            total += f * f * b.w * tw * 2.f;
                            if (d < 0.f && t <= 0.35f)
                                contact += b.w;
                        }
                    }
                }
                return total;
            };
            constexpr int kDirs = 24;
            static const float timesWalk[] = {0.15f, 0.3f, 0.45f, 0.6f, 0.9f, 1.3f};
            const float walk = pd.speed;
            float bestCost = 1e30f, bestDx = 0, bestDy = 0, bestContact = 0, bestDanger = 0;
            float stillContact = 0;
            float stillDanger = danger(0, 0, 0, timesWalk, 6, skill.dodgeMargin, stillContact);
            const float pvLen = std::hypot(pv.vx, pv.vy);
            for (int i = -1; i < kDirs; ++i) {
                float ux = 0, uy = 0;
                if (i >= 0) {
                    const float a = i * 6.2831853f / kDirs;
                    ux = std::cos(a);
                    uy = std::sin(a);
                }
                float contact = 0;
                float dng = i < 0 ? stillDanger : danger(ux, uy, walk, timesWalk, 6, skill.dodgeMargin, contact);
                if (i < 0)
                    contact = stillContact;
                float cost = dng * 10.f;
                if (haveTarget) {
                    const float d0 = std::hypot(tx - pt.x, ty - pt.y);
                    const float d1 = std::hypot(tx - (pt.x + ux * walk * 0.6f), ty - (pt.y + uy * walk * 0.6f));
                    cost -= targetWeight * skill.targetWeightMult * (d0 - d1) / (walk * 0.6f);
                }
                if (pvLen > 20.f && i >= 0)
                    cost -= 0.12f * (ux * pv.vx + uy * pv.vy) / pvLen;
                if (i < 0)
                    cost += 0.35f;
                if (cost < bestCost) {
                    bestCost = cost;
                    bestDx = ux;
                    bestDy = uy;
                    bestContact = contact;
                    bestDanger = dng;
                }
            }
            input.moveX = bestDx;
            input.moveY = bestDy;
            input.dashBufferTimer = 0.f;
            if (dashState.cooldownTimer <= 0.f && !dashState.isActive && !dashState.disabled &&
                (bestContact > 0.f || bestDanger > 2.2f * skill.dashEager)) {
                static const float timesDash[] = {0.55f, 0.8f, 1.1f, 1.4f};
                float bestDash = 1e30f, ddx = bestDx, ddy = bestDy;
                for (int i = 0; i < kDirs; ++i) {
                    const float a = i * 6.2831853f / kDirs, ux = std::cos(a), uy = std::sin(a);
                    float dng = 0.f;
                    for (int k = 0; k < 4; ++k) {
                        const float t = timesDash[k];
                        const float dist = dashSpeed * std::min(t, 0.6f) + walk * 0.5f * std::max(0.f, t - 0.6f);
                        const float cx = pt.x + ux * dist, cy = pt.y + uy * dist;
                        for (const auto& b : threats) {
                            const float d = std::hypot(cx - (b.x + b.vx * t), cy - (b.y + b.vy * t)) - (b.r + pr);
                            if (d < 90.f) {
                                const float f = (90.f - d) / 90.f;
                                dng += f * f * b.w;
                            }
                        }
                        for (const auto& b : statics) {
                            const float d = std::hypot(cx - (b.x + b.vx * t), cy - (b.y + b.vy * t)) - (b.r + pr);
                            if (d < 20.f) {
                                const float f = (20.f - d) / 20.f;
                                dng += f * f * b.w * 2.f;
                            }
                        }
                    }
                    if (haveTarget)
                        dng -= 0.3f * targetWeight *
                               ((std::hypot(tx - pt.x, ty - pt.y) -
                                 std::hypot(tx - (pt.x + ux * dashSpeed * 0.6f), ty - (pt.y + uy * dashSpeed * 0.6f))) /
                                (dashSpeed * 0.6f));
                    if (dng < bestDash) {
                        bestDash = dng;
                        ddx = ux;
                        ddy = uy;
                    }
                }
                if (bestDash + 0.4f < bestDanger || bestContact > 0.f) {
                    input.moveX = ddx;
                    input.moveY = ddy;
                    input.dashBufferTimer = pd.dashBufferWindow;
                }
            }
            int near150 = 0, near260 = 0;
            float nearest = 1e30f;
            for (const auto& b : threats) {
                if (b.w > 1.f)
                    continue;
                const float d = std::hypot(b.x - pt.x, b.y - pt.y);
                nearest = std::min(nearest, d);
                if (d < 150)
                    ++near150;
                if (d < 260)
                    ++near260;
            }
            input.abilityPressed = false;
            if (skillRand() < skill.abilityUse)
                switch (shipId) {
                case 0:
                    input.abilityPressed =
                        near150 >= 3 || (near150 >= 1 && player.get<HPComponent>().current < pd.hp * .4f);
                    break;
                case 2:
                    input.abilityPressed =
                        near260 >= 4 || (near150 >= 2 && player.get<HPComponent>().current < pd.hp * .5f);
                    break;
                default:
                    input.abilityPressed = near260 >= 2 && nearest > 110.f;
                    break;
                }
        };
        Json directorCounts = Json::object();
        uint64_t previousDirectorSpawns = 0;
        float maxPendingAge = 0.f, peakPressure = 0.f;
        std::array<float, 8> directorWaitSeconds{};
        const int reactionFrames = predictive                                   ? skill.react
                                   : policy == "slow"                           ? 45
                                   : (policy == "optimal" || policy == "aware") ? 6
                                                                                : 18;
        // BALANCE_CARD=<UpgradeID> makes the bot always take that card when offered (card value experiments).
        const char* forcedCardEnv = std::getenv("BALANCE_CARD");
        const int forcedCard = forcedCardEnv ? std::atoi(forcedCardEnv) : -1;
        while (t < seconds && player.get<HPComponent>().current > 0) {
            const auto pt = player.get<TransformComponent>();
            if (frames % reactionFrames == 0) {
                input = {};
                float tx = pt.x + std::cos(t * .15f) * 220, ty = pt.y + std::sin(t * .15f) * 220;
                float best = 1e30f;
                // Collect real world weapon drops first; favor a third starter copy,
                // then regular damage weapons over on-kill support when alone.
                float dropScore = -1e30f;
                drops.each([&](const TransformComponent& p, const WeaponPickupData& d) {
                    float dist = std::hypot(p.x - pt.x, p.y - pt.y);
                    float score = -dist;
                    const auto& pw = player.get<PlayerWeapons>();
                    int copies = 0;
                    for (int i = 0; i < pw.count; ++i)
                        if (pw.slots[i].defId == d.defId)
                            ++copies;
                    score += copies == 2 ? 900.f : copies == 1 ? 200.f : 0.f;
                    if (gDataRegistry.getWeapon(d.defId).onKillOnly && pw.count < 3)
                        score -= 700.f;
                    if (score > dropScore) {
                        dropScore = score;
                        tx = p.x;
                        ty = p.y;
                    }
                });
                float bossX = 0.f, bossY = 0.f;
                bool bossAlive = false;
                bosses.each([&](const TransformComponent& bp, const HPComponent& bhp) {
                    if (bhp.current > 0.f) {
                        bossX = bp.x;
                        bossY = bp.y;
                        bossAlive = true;
                    }
                });
                if (dropScore < -1e20f) {
                    if (bossAlive) {
                        const float angle = std::atan2(pt.y - bossY, pt.x - bossX);
                        if (mindset == Mindset::Greedy) {
                            // Close in to effective firing range (~200px) to burn the boss down
                            tx = bossX + std::cos(angle) * 200.f;
                            ty = bossY + std::sin(angle) * 200.f;
                        } else if (mindset == Mindset::Balanced) {
                            // Safe medium combat distance (~320px)
                            tx = bossX + std::cos(angle) * 320.f;
                            ty = bossY + std::sin(angle) * 320.f;
                        } else { // Fearful
                            // Evade far from boss (>= 500px)
                            tx = pt.x + std::cos(angle) * 320.f;
                            ty = pt.y + std::sin(angle) * 320.f;
                        }
                    } else {
                        gems.each([&](const TransformComponent& p) {
                            float d = std::hypot(p.x - pt.x, p.y - pt.y);
                            if (d < best) {
                                best = d;
                                tx = p.x;
                                ty = p.y;
                            }
                        });
                        if (player.get<HPComponent>().current < pd.hp * .65f)
                            health.each([&](const TransformComponent& p) {
                                float d = std::hypot(p.x - pt.x, p.y - pt.y);
                                if (d < 1100) {
                                    tx = p.x;
                                    ty = p.y;
                                }
                            });
                    }
                }
                float dx = tx - pt.x, dy = ty - pt.y, len = std::hypot(dx, dy);
                if (len > 1) {
                    dx /= len;
                    dy /= len;
                }
                if (predictive) {
                    const bool haveTarget =
                        dropScore > -1e20f || bossAlive || best < 1e29f || player.get<HPComponent>().current < pd.hp * .65f;
                    expertSteer(pt, tx, ty, haveTarget, dropScore > -1e20f ? (mindset == Mindset::Greedy ? 2.8f : 1.6f) : (bossAlive ? (mindset == Mindset::Greedy ? 2.0f : 1.2f) : 1.0f));
                } else {
                    float rx = 0, ry = 0, nearest = 1e30f;
                    const float avoidRadius = policy == "slow"                             ? 100.f
                                              : (policy == "optimal" || policy == "aware") ? 230.f
                                                                                           : 160.f;
                    enemies.each([&](const TransformComponent& p, const HPComponent& hp) {
                        if (hp.current <= 0)
                            return;
                        float x = pt.x - p.x, y = pt.y - p.y, d = std::hypot(x, y);
                        nearest = std::min(nearest, d);
                        if (d > 1 && d < avoidRadius) {
                            float w = (avoidRadius - d) / avoidRadius;
                            rx += x / d * w;
                            ry += y / d * w;
                        }
                    });
                    if (policy == "aware") {
                        auto repel = [&](const TransformComponent& p, float radius) {
                            float x = pt.x - p.x, y = pt.y - p.y, d = std::hypot(x, y);
                            if (d > 1 && d < radius) {
                                float w = (radius - d) / radius;
                                rx += x / d * w * 3;
                                ry += y / d * w * 3;
                            }
                        };
                        enemyBullets.each([&](const TransformComponent& p) { repel(p, 100.f); });
                        hazards.each([&](flecs::entity e, const TransformComponent& p) {
                            float radius = 90.f;
                            if (const auto* h = e.try_get<BlackHoleHazard>())
                                radius = h->owner == HazardOwner::Player ? 0.f : h->maximumPullRadius + 60.f;
                            if (const auto* m = e.try_get<MineHazard>())
                                radius = m->owner == HazardOwner::Player ? 0.f : m->blastRadius + 60.f;
                            repel(p, radius);
                        });
                    }
                    dx += rx * (policy == "slow" ? 1.3f : 3.f);
                    dy += ry * (policy == "slow" ? 1.3f : 3.f);
                    len = std::hypot(dx, dy);
                    if (len > 1) {
                        dx /= len;
                        dy /= len;
                    }
                    input.moveX = policy == "idle" ? 0 : dx;
                    input.moveY = policy == "idle" ? 0 : dy;
                    input.dashBufferTimer =
                        policy != "idle" && nearest < (policy == "slow" ? 50 : 100) ? pd.dashBufferWindow : 0;
                    input.abilityPressed = policy != "idle" && nearest < 140;
                }
            } else {
                input.abilityPressed = false;
                input.dashBufferTimer = 0;
            }
            if (player.get<UpgradeHUDState>().active) {
                auto h = player.get<UpgradeHUDState>();
                int chosen = 0;
                float best = -1;
                const auto& up = player.get<PlayerUpgrades>();
                for (int i = 0; i < 3; ++i) {
                    int id = h.cards[i].id;
                    if (id < 0)
                        continue;
                    // Behaviour cards (ids 10-14) rank below every stat card so the
                    // baseline bot ignores them; BALANCE_CARD forces one to measure it.
                    static const float priority[kUpgradeCount] = {5, 6, 7, 3, 4, 2, 1, 9, 10, 8, 0, 0, 0, 0, 0};
                    float score = policy == "slow" ? float(3 - i) : priority[id];
                    if ((policy == "optimal" || policy == "aware") && id == int(UpgradeID::AllCDR))
                        score = 15;
                    if (id == int(UpgradeID::XPAmplifier) && t > 240)
                        score -= 5;
                    if (id == int(UpgradeID::WeaponSynergy) && CountWeaponCards(player.get<PlayerWeapons>()) < 3)
                        score -= 4;
                    if (id == int(UpgradeID::RageCore) && player.get<HPComponent>().current < pd.hp * .5f)
                        score += 3;
                    score -= float(up.stacks[id]) * .2f;
                    if (forcedCard >= 0 && id == forcedCard)
                        score += 1000.f;
                    if (score > best) {
                        best = score;
                        chosen = i;
                    }
                }
                h.clickedCardIdx = chosen;
                player.set<UpgradeHUDState>(h);
                // Resolve actual HUD code with dt=0, as the app freezes combat.
                player.set<InputComponent>({});
                world.set_time_scale(0);
                world.progress(dt);
                world.set_time_scale(1);
                continue;
            }
            player.set<InputComponent>(input);
            const float oldHp = player.get<HPComponent>().current;
            // Pre-step proximity snapshot for damage attribution (bullets/blasts vanish when they hit).
            int preCat[3] = {0, 0, 0};
            float preBullet = 1e30f, preHazard = 1e30f, preEnemy = 1e30f;
            int preEnemyCat = 0;
            {
                const auto pp = player.get<TransformComponent>();
                enemyBodies.each([&](flecs::entity e, const TransformComponent& p, const VelocityComponent& v,
                                     const HitboxComponent& h) {
                    const float d =
                        std::hypot(p.x - pp.x, p.y - pp.y) - h.radius - pd.hitboxRadius - std::hypot(v.vx, v.vy) * dt;
                    if (d < preEnemy) {
                        preEnemy = d;
                        preEnemyCat = e.has<BossTag>() ? 4 : (e.try_get<SpecialEnemyState>() ? 3 : 0);
                    }
                });
                bulletBodies.each([&](flecs::entity e, const TransformComponent& p) {
                    float sp = 0;
                    if (const auto* v = e.try_get<VelocityComponent>())
                        sp = std::hypot(v->vx, v->vy);
                    preBullet =
                        std::min(preBullet, std::hypot(p.x - pp.x, p.y - pp.y) - pd.hitboxRadius - 14.f - sp * dt);
                });
                hazardBodies.each([&](const TransformComponent& p, const HitboxComponent& h) {
                    preHazard = std::min(preHazard, std::hypot(p.x - pp.x, p.y - pp.y) - h.radius - pd.hitboxRadius);
                });
                (void)preCat;
            }
            auto start = std::chrono::steady_clock::now();
            world.progress(dt);
            cpuMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            const auto& director = gSpawnDirector.diagnostics();
            if (director.spawned != previousDirectorSpawns) {
                auto& count = directorCounts[director.lastSpawnedId];
                count = count.is_number_integer() ? count.get<int>() + 1 : 1;
                previousDirectorSpawns = director.spawned;
            }
            maxPendingAge = std::max(maxPendingAge, director.pendingAge);
            peakPressure = std::max(peakPressure, director.pressure);
            directorWaitSeconds[static_cast<int>(director.wait)] += dt;
            t += dt;
            ++frames;
            {
                const float lost = std::max(0.f, oldHp - player.get<HPComponent>().current);
                damageTaken += lost;
                if (lost > 0.01f) {
                    // Attribute to the nearest source in the pre-step snapshot (heuristic, aggregated over a run).
                    int cat = 5;
                    float bestD = 1e30f;
                    if (preEnemy < bestD && preEnemy < 40.f) {
                        bestD = preEnemy;
                        cat = preEnemyCat;
                    }
                    if (preBullet < bestD && preBullet < 40.f) {
                        bestD = preBullet;
                        cat = 1;
                    }
                    if (preHazard < bestD && preHazard < 260.f) {
                        bestD = preHazard;
                        cat = 2;
                    }
                    damageBySource[cat] += lost;
                    {
                        const size_t minute = static_cast<size_t>(std::max(0.f, t) / 60.f);
                        if (damageByMinute.size() <= minute)
                            damageByMinute.resize(minute + 1);
                        damageByMinute[minute][cat] += lost;
                    }
                    {
                        auto& c = lossHist[std::to_string(int(std::lround(lost)))];
                        c = c.is_number_integer() ? c.get<int>() + 1 : 1;
                    }
                    lastLosses.push_back({{"t", t}, {"loss", lost}, {"hp", player.get<HPComponent>().current}});
                    if (lastLosses.size() > 12)
                        lastLosses.erase(lastLosses.begin());
                }
            }
            std::set<flecs::entity_t> aliveBoss;
            bosses.each([&](flecs::entity e, const TransformComponent&, const HPComponent& hp) {
                aliveBoss.insert(e.id());
                if (!bossStarts.count(e.id()))
                    bossStarts[e.id()] = {t, hp.max};
            });
            for (auto it = bossStarts.begin(); it != bossStarts.end();) {
                if (!aliveBoss.count(it->first)) {
                    bossRecords.push_back({{"spawn_s", it->second.first},
                                           {"hp", it->second.second},
                                           {"elapsed_s", t - it->second.first},
                                           {"killed", true}});
                    it = bossStarts.erase(it);
                } else
                    ++it;
            }
            const auto& gs = player.get<GameStats>();
            if (gs.upgradeCount > prevUpgrades) {
                upgradeTimes.push_back(t);
                prevUpgrades = gs.upgradeCount;
            }
            int cards = CountWeaponCards(player.get<PlayerWeapons>());
            if (cards > prevCards) {
                pickupTimes.push_back(t);
                prevCards = cards;
            }
            if (frames % 60 == 0) {
                int ne = int(enemies.count()), nb = int(bullets.count()), nc = VfxCueSize(), nt = int(texts.count());
                peakEnemies = std::max(peakEnemies, ne);
                peakBullets = std::max(peakBullets, nb);
                peakVfxCues = std::max(peakVfxCues, nc);
                peakTexts = std::max(peakTexts, nt);
                float bossHp = -1.f, bossDist = -1.f;
                {
                    const auto pp = player.get<TransformComponent>();
                    bosses.each([&](flecs::entity e, const TransformComponent& bt, const HPComponent& hp) {
                        bossHp = hp.current;
                        bossDist = std::hypot(bt.x - pp.x, bt.y - pp.y);
                    });
                }
                samples.push_back({{"boss_hp", bossHp},
                                   {"boss_dist", bossDist},
                                   {"s", t},
                                   {"hp", player.get<HPComponent>().current},
                                   {"enemies", ne},
                                   {"bullets", nb},
                                   {"vfx_cues", nc},
                                   {"texts", nt},
                                   {"gems", gems.count()},
                                   {"xp", gs.xp},
                                   {"kills", gs.killCount},
                                   {"boss_kills", gs.bossKills},
                                   {"upgrades", gs.upgradeCount},
                                   {"cards", cards},
                                   {"threat", gSpawnDirector.threatLevel()},
                                   {"shake", gScreenShake.amplitude}});
            }
        }
        for (const auto& p : bossStarts)
            bossRecords.push_back({{"spawn_s", p.second.first},
                                   {"hp", p.second.second},
                                   {"elapsed_s", t - p.second.first},
                                   {"killed", false}});
        const auto& gs = player.get<GameStats>();
        Json j = {{"seed", seed},
                  {"policy", policy},
                  {"ship", shipId},
                  {"limit_s", seconds},
                  {"survival_s", t},
                  {"alive", player.get<HPComponent>().current > 0},
                  {"hp", player.get<HPComponent>().current},
                  {"kills", gs.killCount},
                  {"boss_kills", gs.bossKills},
                  {"xp", gs.xp},
                  {"upgrades", gs.upgradeCount},
                  {"damage_taken", damageTaken},
                  {"loss_hist", lossHist},
                  {"last_losses", lastLosses},
                  {"damage_by_source_contact_bullet_hazard_special_boss_other", damageBySource},
                  {"damage_by_minute", damageByMinute},
                  {"total_damage", gs.totalDamage},
                  {"bullet_damage", gs.bulletDamage},
                  {"peak_enemies", peakEnemies},
                  {"peak_bullets", peakBullets},
                  {"peak_vfx_cues", peakVfxCues},
                  {"peak_texts", peakTexts},
                  {"pool_failures", gPoolManager.acquireFailures()},
                  {"cpu_ms_per_step", cpuMs / std::max(1, frames)},
                  {"bosses", bossRecords},
                  {"upgrade_times", upgradeTimes},
                  {"weapon_pickup_times", pickupTimes},
                  {"samples", samples},
                  {"audio_events", Json::object()}};
        j["suppressed_damage_texts"] = SuppressedDamageTextCount();
        j["profile"] = profile;
        j["director"] = {{"counts", directorCounts},
                         {"max_pending_age_s", maxPendingAge},
                         {"peak_pressure", peakPressure},
                         {"wait_seconds_none_empty_saving_cadence_crowd_pressure_placement_pool", directorWaitSeconds},
                         {"selected", gSpawnDirector.diagnostics().selected},
                         {"spawned", gSpawnDirector.diagnostics().spawned},
                         {"canceled", gSpawnDirector.diagnostics().canceled},
                         {"pending", gSpawnDirector.diagnostics().pendingId}};
        j["final_slots"] = player.get<PlayerWeapons>().count;
        for (const auto& p : audioCounts)
            j["audio_events"][std::to_string(p.first)] = p.second;
        std::ofstream f(output);
        if (!f)
            throw std::runtime_error("cannot open output");
        f << j.dump(2);
        std::cout << "BALANCE " << policy << " ship=" << shipId << " seed=" << seed << " survival=" << t
                  << " kills=" << gs.killCount << " bosses=" << gs.bossKills << " upgrades=" << gs.upgradeCount << '\n';
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
