#include "core/game_runtime.hpp"

#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "core/spawn_director.hpp"
#include "data/data_registry.hpp"
#include "input/input_manager.hpp"
#include "progression/progression_manager.hpp"
#include "progression/progression_service.hpp"
#include "render/camera_state.hpp"
#include "ui/ui_input_router.hpp"

GameRuntime GetGameRuntime() {
    return {
        &gDataRegistry,       &gPoolManager,  &gSpatialHash,   &gSpawnDirector, &gProgression,
        &gProgressionService, &gInputManager, &gUiInputRouter, &gCameraState,
    };
}
