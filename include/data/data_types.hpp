#pragma once

// Umbrella for the POD structs used by data-driven config. Fields use camelCase
// C++ and map from snake_case JSON keys in DataRegistry. Each domain lives in
// its own header; include only what you need.

#include "data/enemy_data.hpp"
#include "data/balance_data.hpp"
#include "data/weapon_data.hpp"
#include "data/director_data.hpp"
#include "data/upgrade_data.hpp"
#include "data/presentation_data.hpp"
#include "data/ai_data.hpp"
#include "data/ability_data.hpp"
#include "data/boss_data.hpp"
