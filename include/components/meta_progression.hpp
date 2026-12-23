#pragma once
#include "progression/tech_tree.hpp"
#include <string>
#include <vector>

struct MetaProgressionData {
    int ec = 0;
    int bestScore = 0; // survivalTime + kills composite score
    std::vector<std::string> unlockedWeapons;
    PlayerTechTree tree;
};
