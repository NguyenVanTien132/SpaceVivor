#pragma once

#include "components/gameplay.hpp"
#include "components/meta_progression.hpp"
#include "progression/tech_tree.hpp"
#include "nlohmann/json.hpp"

#include <functional>
#include <string>
#include <vector>

#include "flecs.h"

struct TechTreeViewModelRow {
    int branchIndex = 0;
    int level = 0;
    bool maxed = false;
    bool canBuy = false;
};

struct TechTreeViewModel {
    int ec = 0;
    int totalSpent = 0;
    std::vector<TechTreeViewModelRow> rows;
};

class ProgressionService {
public:
    void loadIntoWorld(flecs::world& world) const;
    void applyMetaJsonToWorld(flecs::world& world, const nlohmann::json& data) const;
    void refreshWorldFromMeta(flecs::world& world) const;
    bool saveFromWorld(flecs::world& world) const;
    bool awardPostMatch(flecs::world& world, const ResultSnapshot& snapshot) const;

    void applyWeaponUnlockToWorld(flecs::world& world, const std::string& weaponKey, int ecRemaining) const;
    void applyUpgradePurchaseToWorld(flecs::world& world, int branchIndex, int newLevel, int ecRemaining) const;
    void applyRespecToWorld(flecs::world& world, int ecRemaining) const;

    TechTreeViewModel buildTechTreeViewModel(const MetaProgressionData& meta) const;
};

extern ProgressionService gProgressionService;
