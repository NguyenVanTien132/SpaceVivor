#include "systems/camera_system.hpp"
#include "core/ecs_world.hpp"
#include "render/camera_state.hpp"
#include "components/transform.hpp"
#include "components/tags.hpp"

#include <cmath>

void RegisterCameraSystem(flecs::world& world) {
    // Smooth follow via frame-rate-independent exponential decay. This runs in
    // PhaseCameraUpdate so the camera is current before rendering starts.
    world.system<const TransformComponent>()
        .with<PlayerTag>()
        .kind(PhaseCameraUpdate)
        .each([](flecs::entity e, const TransformComponent& pos) {
            // A single non-finite player position would poison camera.target
            // permanently (lerp can never recover from NaN); skip such frames.
            if (!std::isfinite(pos.x) || !std::isfinite(pos.y))
                return;

            float dt = e.world().delta_time();
            float speed = gCameraState.followSpeed;

            // t is the fraction of the gap to close this frame.
            float t = 1.f - std::exp(-speed * dt);

            gCameraState.camera.target.x += (pos.x - gCameraState.camera.target.x) * t;
            gCameraState.camera.target.y += (pos.y - gCameraState.camera.target.y) * t;
        });
}
