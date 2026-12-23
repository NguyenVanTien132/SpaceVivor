#include "progression/progression_service.hpp"

#include <climits>
#include <cstdint>
#include <limits>
#include "components/combat.hpp"
#include "components/meta_progression_codec.hpp"
#include "components/tags.hpp"
#include "components/player_ship.hpp"
#include "data/data_registry.hpp"
#include "progression/local_cache.hpp"
#include "progression/progression_json.hpp"
#include "progression/tech_tree.hpp"

#include <algorithm>
#include <iostream>

ProgressionService gProgressionService;

namespace {
void ApplyMetaToRuntimeState(const MetaProgressionData& meta, HPComponent& hp, PlayerStats& playerStats,
                             MagnetState& magnet, GameStats& stats, PlayerShipId shipId) {
    const auto& playerData = gDataRegistry.getPlayer();
    const PlayerShipDefinition& ship = GetPlayerShipDefinition(shipId);
    const float prevMax = hp.max > 0.f ? hp.max : ship.baseHp;
    const float hpRatio = prevMax > 0.f ? std::clamp(hp.current / prevMax, 0.f, 1.f) : 1.f;

    buildTechTreeBonuses(meta.tree);

    playerStats.speed = ship.baseSpeed * gTechTreeBonuses.moveSpeedMult;
    playerStats.magnetRadius = playerData.magnetRadius * gTechTreeBonuses.magnetRadiusMult;
    magnet.radius = playerStats.magnetRadius;

    hp.max = ship.baseHp * gTechTreeBonuses.maxHPMult;
    hp.current = hp.max * hpRatio;

    stats.energyCrystals = meta.ec;
}

void UpdateWorldMeta(flecs::world& world, const std::function<void(MetaProgressionData&)>& mutator) {
    world.query_builder<MetaProgressionData, HPComponent, PlayerStats, MagnetState, GameStats>()
        .with<PlayerTag>()
        .build()
        .each([&](flecs::entity player, MetaProgressionData& meta, HPComponent& hp, PlayerStats& playerStats,
                  MagnetState& magnet, GameStats& stats) {
            mutator(meta);
            const auto* sel = player.try_get<PlayerShipSelection>();
            const PlayerShipId shipId = sel ? sel->id : PlayerShipId::Vanguard;
            ApplyMetaToRuntimeState(meta, hp, playerStats, magnet, stats, shipId);
        });
}

void RefreshWorldFromMetaImpl(flecs::world& world) {
    world.query_builder<const MetaProgressionData, HPComponent, PlayerStats, MagnetState, GameStats>()
        .with<PlayerTag>()
        .build()
        .each([](flecs::entity player, const MetaProgressionData& meta, HPComponent& hp, PlayerStats& playerStats,
                 MagnetState& magnet, GameStats& stats) {
            const auto* sel = player.try_get<PlayerShipSelection>();
            const PlayerShipId shipId = sel ? sel->id : PlayerShipId::Vanguard;
            ApplyMetaToRuntimeState(meta, hp, playerStats, magnet, stats, shipId);
        });
}
} // namespace

void ProgressionService::loadIntoWorld(flecs::world& world) const {
    applyMetaJsonToWorld(world, gLocalCache.meta);
}

void ProgressionService::applyMetaJsonToWorld(flecs::world& world, const nlohmann::json& data) const {
    world.query_builder<MetaProgressionData, HPComponent, PlayerStats, MagnetState, GameStats>()
        .with<PlayerTag>()
        .build()
        .each([&](flecs::entity player, MetaProgressionData& meta, HPComponent& hp, PlayerStats& playerStats,
                  MagnetState& magnet, GameStats& stats) {
            ApplyMetaProgressionJson(data, meta);
            const auto* sel = player.try_get<PlayerShipSelection>();
            const PlayerShipId shipId = sel ? sel->id : PlayerShipId::Vanguard;
            ApplyMetaToRuntimeState(meta, hp, playerStats, magnet, stats, shipId);
        });
}

void ProgressionService::refreshWorldFromMeta(flecs::world& world) const {
    RefreshWorldFromMetaImpl(world);
}

bool ProgressionService::saveFromWorld(flecs::world& world) const {
    bool saved = false;
    world.query_builder<const MetaProgressionData>().with<PlayerTag>().build().each(
        [&](const MetaProgressionData& meta) {
            nlohmann::json candidateMeta = BuildMetaProgressionJson(meta);
            EnsureProgressionMetaShape(candidateMeta);
            saved = CommitMetaWithRollback(candidateMeta);
        });
    return saved;
}

bool ProgressionService::awardPostMatch(flecs::world& world, const ResultSnapshot& snapshot) const {
    bool applied = false;
    int persistedEc = 0;
    UpdateWorldMeta(world, [&](MetaProgressionData& meta) {
        int64_t newEC = static_cast<int64_t>(snapshot.energyCrystals) + snapshot.earnedEC;
        meta.ec = static_cast<int>(std::max(INT64_C(0), std::min(newEC, static_cast<int64_t>(INT_MAX / 2))));
        const double safeSurvival = std::clamp(static_cast<double>(snapshot.survivalTime), 0.0,
                                               static_cast<double>(std::numeric_limits<int>::max()));
        const std::int64_t score64 = static_cast<std::int64_t>(safeSurvival) + std::max(0, snapshot.kills);
        const int finalScore = static_cast<int>(std::min<std::int64_t>(score64, std::numeric_limits<int>::max()));
        meta.bestScore = std::max(meta.bestScore, finalScore);
        persistedEc = meta.ec;

        applied = true;
    });
    if (!applied)
        return false;
    const bool saved = saveFromWorld(world);
    if (saved) {
        std::cout << "[Progression] Post-match awarded +" << snapshot.earnedEC << " EC newTotal=" << persistedEc
                  << "\n";
    } else {
        std::cerr << "[Progression] Post-match award: disk save failed — retrying "
                     "each frame while the result screen stays open; reward not yet "
                     "persisted to disk\n";
    }
    return saved;
}

void ProgressionService::applyWeaponUnlockToWorld(flecs::world& world, const std::string& weaponKey,
                                                  int ecRemaining) const {
    UpdateWorldMeta(world, [&](MetaProgressionData& meta) {
        if (std::find(meta.unlockedWeapons.begin(), meta.unlockedWeapons.end(), weaponKey) ==
            meta.unlockedWeapons.end()) {
            meta.unlockedWeapons.push_back(weaponKey);
        }
        meta.ec = ecRemaining;
    });
}

void ProgressionService::applyUpgradePurchaseToWorld(flecs::world& world, int branchIndex, int newLevel,
                                                     int ecRemaining) const {
    // branchIndex originates from UI; guard the fixed-size levels[] array write.
    if (branchIndex < 0 || branchIndex >= PlayerTechTree::kCount)
        return;
    UpdateWorldMeta(world, [&](MetaProgressionData& meta) {
        meta.ec = ecRemaining;
        meta.tree.levels[branchIndex] = newLevel;
    });
}

void ProgressionService::applyRespecToWorld(flecs::world& world, int ecRemaining) const {
    UpdateWorldMeta(world, [&](MetaProgressionData& meta) {
        for (int& level : meta.tree.levels)
            level = 0;
        meta.ec = ecRemaining;
    });
}

TechTreeViewModel ProgressionService::buildTechTreeViewModel(const MetaProgressionData& meta) const {
    TechTreeViewModel vm;
    vm.ec = meta.ec;
    vm.totalSpent = meta.tree.totalECSpent();
    vm.rows.reserve(PlayerTechTree::kCount);
    for (int i = 0; i < PlayerTechTree::kCount; ++i) {
        const auto& def = kBranchDefs[i];
        const int level = meta.tree.levels[i];
        vm.rows.push_back({
            i,
            level,
            level >= def.maxLevel,
            meta.ec >= def.costPerLevel && level < def.maxLevel,
        });
    }
    return vm;
}
