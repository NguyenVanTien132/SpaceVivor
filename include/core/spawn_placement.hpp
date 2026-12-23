#pragma once

#include "data/data_types.hpp"

#include <stdint.h>

struct SpawnPlacementInput {
    EnvironmentDNAData dna;
    float playerX = 0.f;
    float playerY = 0.f;
    float playerVx = 0.f;
    float playerVy = 0.f;
    float camHalfW = 0.f;
    float camHalfH = 0.f;
};

struct SpawnPlacementResult {
    float x = 0.f;
    float y = 0.f;
};

SpawnPlacementResult PickSpawnPlacement(const SpawnPlacementInput& input, uint64_t& rng);
