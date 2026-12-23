#pragma once

#include "flecs.h"

// Phase declarations (defined in ecs_world.cpp)
extern flecs::entity PhaseInput;
extern flecs::entity PhaseMovement;
extern flecs::entity PhaseCollision;
extern flecs::entity PhaseCombat;
extern flecs::entity PhaseAudio; // after PhaseCombat, before PhaseCameraUpdate
extern flecs::entity PhaseCameraUpdate;
extern flecs::entity PhaseRender;
extern flecs::entity PhaseDebug;

// Forward declarations
class SpatialHash;
class PoolManager;
class DataRegistry;

// Wrapper structs for Flecs dependency injection
struct SpatialHashRef {
    SpatialHash* ptr = nullptr;
};
struct PoolManagerRef {
    PoolManager* ptr = nullptr;
};
struct DataRegistryRef {
    DataRegistry* ptr = nullptr;
};

// Initialize world: register all components and systems
void InitECSWorld(flecs::world& world);
