#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

// Eight permanent-stat branches.

enum class TechBranch : int {
    AllDamage = 0,    // +1% per level, max 25 levels
    AllCDR = 1,       // +1% CDR per level, max 20
    MagnetRadius = 2, // +1% range per level, max 30
    ECBonus = 3,      // +1% EC earned per level, max 50
    MaxHP = 4,        // +1% max HP per level, max 20
    MoveSpeed = 5,    // +1% speed per level, max 20
    CritChance = 6,   // +1% per level, max 20
    CritDamage = 7,   // +5% per level, max 20
    COUNT = 8
};

struct TechBranchDef {
    const char* name;
    const char* description;
    int costPerLevel;    // EC cost per level / per charge purchase
    int maxLevel;        // max purchasable level (hard cap)
    float bonusPerLevel; // % bonus per level
};

// Constexpr branch definitions
inline constexpr TechBranchDef kBranchDefs[static_cast<int>(TechBranch::COUNT)] = {
    {"All Damage", "All weapon damage output", 200, 25, 1.f},
    {"Weapon CDR", "All weapon cooldown reduction", 150, 20, 1.f},
    {"Magnet Radius", "Gem attraction radius", 100, 30, 1.f},
    {"EC Bonus", "Energy Crystals earned per run", 200, 50, 1.f},
    {"Max HP", "Ship max health", 150, 20, 1.f},
    {"Move Speed", "Ship movement speed", 150, 20, 1.f},
    {"Crit Chance", "Global critical hit chance", 200, 20, 1.f},
    {"Crit Damage", "Global crit multiplier", 200, 20, 5.f},
};

static_assert(std::size(kBranchDefs) == static_cast<std::size_t>(TechBranch::COUNT),
              "kBranchDefs size must match TechBranch::COUNT");

// Current player tech tree state.
struct PlayerTechTree {
    static constexpr int kCount = static_cast<int>(TechBranch::COUNT);
    int levels[kCount] = {};

    int getLevel(TechBranch b) const { return levels[static_cast<int>(b)]; }

    // Percent bonus for a branch.
    float getBonusPct(TechBranch b) const {
        return levels[static_cast<int>(b)] * kBranchDefs[static_cast<int>(b)].bonusPerLevel;
    }

    // Multiplier form: 1 + bonus%/100
    float getMult(TechBranch b) const { return 1.f + getBonusPct(b) / 100.f; }

    // Total EC invested (for Respec refund estimate).
    int totalECSpent() const {
        int total = 0;
        for (int i = 0; i < kCount; ++i)
            total += levels[i] * kBranchDefs[i].costPerLevel;
        return total;
    }

    bool canBuy(TechBranch b) const {
        int i = static_cast<int>(b);
        return levels[i] < kBranchDefs[i].maxLevel;
    }
};

// Runtime bonus state derived from PlayerTechTree — applied once at match start.
struct TechTreeBonusState {
    float allDamageMult = 1.f;    // weapon_system.cpp
    float allCDRMult = 1.f;       // weapon_system.cpp (cooldown *= 1/(1+cdr%))
    float magnetRadiusMult = 1.f; // applied to PlayerStats
    float ecBonusMult = 1.f;      // combat_system.cpp earnedEC * mult
    float maxHPMult = 1.f;        // applied to HPComponent
    float moveSpeedMult = 1.f;    // applied to PlayerStats
    float critChanceAdd = 0.f;    // weapon_system.cpp
    float critDamageAdd = 0.f;    // weapon_system.cpp
};
extern TechTreeBonusState gTechTreeBonuses;

// Compute gTechTreeBonuses from PlayerTechTree (call once at match start).
inline void buildTechTreeBonuses(const PlayerTechTree& tree) {
    gTechTreeBonuses.allDamageMult = tree.getMult(TechBranch::AllDamage);
    float cdrPct = tree.getBonusPct(TechBranch::AllCDR);
    gTechTreeBonuses.allCDRMult = 1.f / std::max(0.2f, 1.f + cdrPct / 100.f);
    gTechTreeBonuses.magnetRadiusMult = tree.getMult(TechBranch::MagnetRadius);
    gTechTreeBonuses.ecBonusMult = tree.getMult(TechBranch::ECBonus);
    gTechTreeBonuses.maxHPMult = tree.getMult(TechBranch::MaxHP);
    gTechTreeBonuses.moveSpeedMult = tree.getMult(TechBranch::MoveSpeed);
    gTechTreeBonuses.critChanceAdd = tree.getBonusPct(TechBranch::CritChance) / 100.f;
    gTechTreeBonuses.critDamageAdd = tree.getBonusPct(TechBranch::CritDamage) / 100.f;
}
