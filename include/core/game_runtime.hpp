#pragma once

struct CameraState;
class DataRegistry;
class PoolManager;
class SpatialHash;
class SpawnDirector;
class LocalProgressionManager;
class ProgressionService;
class InputManager;
class UIInputRouter;

struct GameRuntime {
    DataRegistry* data = nullptr;
    PoolManager* pools = nullptr;
    SpatialHash* spatial = nullptr;
    SpawnDirector* spawn = nullptr;
    LocalProgressionManager* progression = nullptr;
    ProgressionService* progressionService = nullptr;
    InputManager* input = nullptr;
    UIInputRouter* uiInput = nullptr;
    CameraState* camera = nullptr;
};

GameRuntime GetGameRuntime();

// Longest simulation step a single frame may take. A slower frame is clamped to it, so a
// stall cannot carry entities through each other.
constexpr float kMaxFrameStepSeconds = 0.05f;
