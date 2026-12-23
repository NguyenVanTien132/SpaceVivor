#include "systems/weapon_system.hpp"
#include "core/ecs_world.hpp"
#include "core/math_constants.hpp"
#include "core/pool_manager.hpp"
#include "data/data_registry.hpp"
#include "render/camera_state.hpp" // for gCameraState (SpawnWeaponSet spawn positions)
#include "systems/bullet_factory.hpp"
#include "systems/ability_effects.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/devtool_state.hpp"
#include "systems/hazard_system.hpp"
#include "systems/weapon_rules.hpp"
#include "systems/weapon_targeting.hpp"
#include "progression/tech_tree.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/meta_progression.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "systems/audio_system.hpp" // bullet fire + impact sounds
#include <cmath>
#ifdef _DEBUG
#include <iostream>
#endif
#include <algorithm> // std::max, std::min, std::swap

#include "core/xorshift64.hpp" // shared XorShift64 implementation

// XorShift64 used for fallback-direction RNG.
static uint64_t s_weaponRng = 0xDEADBEEFCAFE1234ULL;
// Angle offset for bullet i out of count at total spread (radians).
// Full-circle weapons (total >= 2*pi, e.g. Scatter Gun ultimate) distribute evenly
// with step total/count so the first and last bullet don't overlap.
static float spreadOff(int i, int count, float total) {
    if (count <= 1)
        return 0.f;
    if (total >= kTwoPi)
        return total * static_cast<float>(i) / static_cast<float>(count);
    return -total * 0.5f + static_cast<float>(i) / (count - 1) * total;
}

// Merge mechanic helper.

bool GiveWeapon(PlayerWeapons& pw, int defId) {
    if (defId < 0)
        return false;
    return GiveWeaponByDef(pw, gDataRegistry.getWeapon(defId));
}

// Weapon pickup group spawn.

static int s_nextGroupId = 0;

// monotonically increasing volley id; each fired volley gets a unique one
// so Lasso/Helix bullets only link within their own volley (not across shots).
static int s_volleyId = 0;

// Reset all run-scoped state owned by weapon_system.cpp (group ids, volley ids and
// weapon RNGs) so a new run is deterministic.
void ResetWeaponSystemState(uint64_t seed) {
    s_nextGroupId = 0;
    s_volleyId = 0;
    s_weaponRng = seed ? seed : 0xDEADBEEFCAFE1234ULL;
}

int SpawnWeaponSet(flecs::world& world, float /*bossX*/, float /*bossY*/, bool forceSpawn, WeaponQueueState* pWqs) {
    // Queue gate: if a batch is already on the map, enqueue the next one.
    WeaponQueueState* wqs = pWqs;
    if (!wqs) {
        world.query_builder<WeaponQueueState>().build().each([&](WeaponQueueState& s) { wqs = &s; });
    }

    bool hasActiveMapWeapons = false;
    if (!forceSpawn) {
        world.query_builder<const WeaponPickupData>().with<WeaponEntityTag>().with<ActiveTag>().build().each(
            [&](const WeaponPickupData&) { hasActiveMapWeapons = true; });
    }

    if (!forceSpawn && wqs && (wqs->activeGroupId != -1 || hasActiveMapWeapons)) {
        ++wqs->pendingBatches;
#ifdef _DEBUG
        std::cout << "[WeaponQueue] Batch queued (pending=" << wqs->pendingBatches << ")\n";
#endif
        return -1;
    }

    int groupId = ++s_nextGroupId;

    // Camera center and viewport half-extents in world units
    float camX = gCameraState.camera.target.x;
    float camY = gCameraState.camera.target.y;
    float zoom = gCameraState.camera.zoom > 0.f ? gCameraState.camera.zoom : 1.f;
    float halfW = gCameraState.baseWidth / (2.f * zoom);
    float halfH = gCameraState.baseHeight / (2.f * zoom);
    // Place entities just outside the diagonal of the viewport + extra margin
    float offDist = std::hypot(halfW, halfH) + gDataRegistry.getPlayer().weaponSpawnMargin;

    // Random base angle so the trio rotates each boss death
    float baseAngle = randF(s_weaponRng) * 6.28318f;

    std::vector<std::string> unlockedWeaponKeys;
    world.query_builder<const MetaProgressionData>().with<PlayerTag>().build().each(
        [&](const MetaProgressionData& meta) { unlockedWeaponKeys = meta.unlockedWeapons; });

    PlayerWeapons ownedWeapons{};
    world.query_builder<const PlayerWeapons>().with<PlayerTag>().with<ActiveTag>().build().each(
        [&](const PlayerWeapons& pw) { ownedWeapons = pw; });

    // Build the drop pool from free starter weapons plus paid weapons unlocked
    // in the Arsenal. Ultimate definitions never drop directly.
    std::vector<int> basePool;
    for (const auto& w : gDataRegistry.getAllWeapons()) {
        if (w.id >= 0 && w.id < kUltimateIdOffset && w.ultimateDefId >= 0 &&
            IsWeaponUnlockedForDrop(w, unlockedWeaponKeys)) {
            basePool.push_back(w.id);
        }
    }
    const auto& plr = gDataRegistry.getPlayer();
    std::vector<int> usefulPool;
    for (int id : basePool)
        if (IsWeaponUsefulForDrop(gDataRegistry.getWeapon(id), ownedWeapons))
            usefulPool.push_back(id);
    // Preserve the existing number of distinct choices even in a mono-family
    // full inventory. Filtering must never turn a trio into a single pickup.
    const int requiredChoices = std::min(plr.weaponDropCount, static_cast<int>(basePool.size()));
    if (static_cast<int>(usefulPool.size()) >= requiredChoices)
        basePool.swap(usefulPool);
    const int kNumRegular = static_cast<int>(basePool.size());
    std::vector<int> pool = basePool;
    const auto& vfx = gDataRegistry.getVFX();
    // Clamp to the pool size: we can never drop more distinct weapons than exist,
    // and this keeps every pool[i] access below in bounds.
    const int dropCount = std::min(plr.weaponDropCount, kNumRegular);
    std::vector<int> ownedCandidates;
    for (int s = 0; s < ownedWeapons.count; ++s) {
        const int id = ownedWeapons.slots[s].defId;
        if (id >= 0 && id < kUltimateIdOffset && std::find(basePool.begin(), basePool.end(), id) != basePool.end()) {
            ownedCandidates.push_back(id);
        }
    }
    // The configured bias is a per-batch probability, not one independent roll
    // per displayed slot. At most one owned regular weapon is forced into the
    // trio; Ultimates intentionally do not count as owning their base weapon.
    bool preferOwned = !ownedCandidates.empty() && randF(s_weaponRng) < std::clamp(plr.weaponOwnedOfferBias, 0.f, 1.f);
    auto chooseWeightedPosition = [&](const std::vector<int>& positions) {
        std::vector<WeaponRarity> rarities;
        std::vector<float> scales;
        rarities.reserve(positions.size());
        scales.reserve(positions.size());
        for (int position : positions) {
            const WeaponDef& def = gDataRegistry.getWeapon(pool[position]);
            rarities.push_back(def.rarity);
            scales.push_back(WeaponDropWeightScale(def, ownedWeapons));
        }
        const int selected = SelectWeightedWeaponCandidateIndex(rarities, plr, randF(s_weaponRng), scales);
        return selected >= 0 ? positions[selected] : positions.front();
    };
    for (int i = 0; i < dropCount; ++i) {
        std::vector<int> available;
        available.reserve(kNumRegular - i);
        for (int k = i; k < kNumRegular; ++k)
            available.push_back(k);
        int j = chooseWeightedPosition(available);
        if (preferOwned) {
            std::vector<int> availableOwned;
            for (int k = i; k < kNumRegular; ++k) {
                if (std::find(ownedCandidates.begin(), ownedCandidates.end(), pool[k]) != ownedCandidates.end())
                    availableOwned.push_back(k);
            }
            if (!availableOwned.empty()) {
                j = chooseWeightedPosition(availableOwned);
                preferOwned = false;
            }
        }
        std::swap(pool[i], pool[j]);
    }

    for (int i = 0; i < dropCount; ++i) {
        float angle = baseAngle + (6.28318f / static_cast<float>(dropCount)) * i;
        float wx = camX + std::cos(angle) * offDist;
        float wy = camY + std::sin(angle) * offDist;

        world.entity()
            .add<ActiveTag>()
            .add<WeaponEntityTag>()
            .set<TransformComponent>({wx, wy})
            .set<HitboxComponent>({vfx.weaponPickupRadius})
            .set<RenderComponent>(
                {vfx.weaponPickupRadius, vfx.weaponPickupR, vfx.weaponPickupG, vfx.weaponPickupB, 230})
            .set<WeaponPickupData>({pool[i], plr.weaponPickupLifetime, groupId});
    }

#ifdef _DEBUG
    std::cout << "[Weapons] Spawned weapon set (group=" << groupId << ") count=" << dropCount << "\n";
#endif
    if (wqs)
        wqs->activeGroupId = groupId;
    return groupId;
}

// Seed Gun on-kill bullet burst.

void fireWeaponOnKill(float x, float y, const WeaponDef& def, float weaponFamilyDamageMult) {
#ifdef SPACEVIVOR_DEVTOOL
    if (gDevToolHoldFire)
        return;
#endif
    FireWeaponOnKillBurst(x, y, def, s_weaponRng, weaponFamilyDamageMult);
}

// System registration

void RegisterWeaponSystem(flecs::world& world) {
    flecs::query<const TransformComponent, const VelocityComponent, PlayerWeapons> qPlayer =
        world.query_builder<const TransformComponent, const VelocityComponent, PlayerWeapons>()
            .with<PlayerTag>()
            .with<ActiveTag>()
            .build();

    flecs::query<const TransformComponent, const HitboxComponent, const HPComponent> qEnemies =
        world.query_builder<const TransformComponent, const HitboxComponent, const HPComponent>()
            .with<EnemyTag>()
            .with<ActiveTag>()
            .build();

    BossTargetQuery qBosses = world.query_builder<const TransformComponent, const HitboxComponent, const HPComponent>()
                                  .with<BossTag>()
                                  .with<ActiveTag>()
                                  .build();

    // Fire player weapons on their cooldown cadence.
    world.system("WeaponFireSystem").kind(PhaseCombat).run([qPlayer, qEnemies, qBosses](flecs::iter& it) {
#ifdef SPACEVIVOR_DEVTOOL
        if (gDevToolHoldFire)
            return; // cooldowns wait too, so the weapons resume on their old cadence
#endif
        float dt = it.delta_time();
        const float haste = OverclockHaste(it.world());
        qPlayer.each([&](flecs::entity e, const TransformComponent& pt, const VelocityComponent& pv,
                         PlayerWeapons& pw) {
            if (const HPComponent* hp = e.try_get<HPComponent>()) {
                if (hp->current <= 0.f)
                    return;
            }
            for (int s = 0; s < pw.count; ++s) {
                WeaponInstance& inst = pw.slots[s];
                if (inst.defId < 0)
                    continue;

                const WeaponDef& def = gDataRegistry.getWeapon(inst.defId);
                const int familyId = WeaponFamilyBaseDefId(def, gDataRegistry.getAllWeapons());
                const float familyDamageMult = WeaponFamilyDamageMultiplier(pw, familyId);
                // On-kill-only weapons (e.g. Seed Gun) never fire on the normal
                // cadence; their bullets come solely from combat_system's on-kill
                // burst.
                if (def.onKillOnly) {
                    inst.cooldownTimer = 0.f;
                    continue;
                }
                inst.cooldownTimer -= dt * CooldownTickScale(e) * haste;
                if (inst.cooldownTimer > 0.f)
                    continue;
                // Combine CDR before applying to prevent double-flooring (each source floors at 0.1)
                float effectiveCDR = std::max(0.1f, gTechTreeBonuses.allCDRMult * gUpgradeBonuses.allCDRMult);
                inst.cooldownTimer = def.cooldown * effectiveCDR;

                // Resolve fire direction.
                float dx = 0.f, dy = -1.f;
                // Boss-first weapons shoot a boss in range head-on, every bullet on the same line.
                const bool bossShot = def.targeting == TargetingType::LineMaxBossFirst &&
                                      ResolveBossShot(pt.x, pt.y, def.bulletSpeed, def.bulletSpeed * def.bulletLifetime,
                                                      qBosses, dx, dy);
                if (!bossShot)
                    ResolveWeaponTarget(def.targeting, pt.x, pt.y, pv.vx, pv.vy, qEnemies, s_weaponRng, dx, dy);
                const float spread = bossShot ? 0.f : def.spreadAngle;

                float base = std::atan2(dy, dx);
                EmitAudioEvent(WeaponSoundForFamily(familyId), 0.8f, pt.x, pt.y, 200);
                int vg = ++s_volleyId; // per-volley link group

                for (int i = 0; i < def.bulletCount; ++i) {
                    float a = base + spreadOff(i, def.bulletCount, spread);
                    float vx = std::cos(a) * def.bulletSpeed;
                    float vy = std::sin(a) * def.bulletSpeed;
                    SpawnPlayerBullet(pt.x, pt.y, vx, vy, def, vg, familyDamageMult);
                }

                // ExtraShot: X% chance to fire
                // extraShotCount additional bullets in random spread directions.
                if (def.extraShotChance > 0.f && randF(s_weaponRng) < def.extraShotChance) {
                    // Use at least 10 deg spread so bullets with spreadAngle==0
                    // don't stack on top of each other (no visual separation).
                    const float extraSpread = def.spreadAngle > 0.f ? def.spreadAngle : (10.f * kPI / 180.f);
                    for (int i = 0; i < def.extraShotCount; ++i) {
                        float a = base + (randF(s_weaponRng) - 0.5f) * extraSpread;
                        float vx = std::cos(a) * def.bulletSpeed;
                        float vy = std::sin(a) * def.bulletSpeed;
                        SpawnPlayerBullet(pt.x, pt.y, vx, vy, def, vg, familyDamageMult);
                    }
                }

                // Twin Volley / Vanguard passive: one extra bullet, scattered like
                // the ExtraShot bullets above so it never stacks on the main shot.
                if (def.acceptsBulletMods) {
                    const float volleyChance = VolleyChance();
                    if (volleyChance > 0.f && randF(s_weaponRng) < volleyChance) {
                        const float extraSpread = def.spreadAngle > 0.f ? def.spreadAngle : (10.f * kPI / 180.f);
                        const float a = base + (randF(s_weaponRng) - 0.5f) * extraSpread;
                        SpawnPlayerBullet(pt.x, pt.y, std::cos(a) * def.bulletSpeed, std::sin(a) * def.bulletSpeed, def,
                                          vg, familyDamageMult);
                    }
                }
            }
        });
    });

    RegisterBulletHitSystem(world);
}
