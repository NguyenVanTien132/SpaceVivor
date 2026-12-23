#include "systems/devtool_perf.hpp"

#ifdef SPACEVIVOR_DEVTOOL

#include <algorithm>
#include <string_view>
#include <utility>

namespace {

// The flecs timer is a float running total, so a long run would round small systems to zero.
float TakeSeconds(const ecs_system_t* system) {
    return std::exchange(const_cast<ecs_system_t*>(system)->time_spent, ecs_ftime_t{0});
}

std::string_view NameOf(const flecs::world& world, flecs::entity_t id) {
    const char* name = id ? ecs_get_name(world, id) : nullptr;
    return name ? std::string_view(name) : std::string_view();
}

} // namespace

void SystemTimeSampler::setActive(flecs::world& world, bool on) {
    if (on == active_)
        return;
    active_ = on;
    ecs_measure_system_time(world, on);
    if (!on)
        return;

    systems_.clear();
    world.query_builder<>().with(flecs::System).build().each([&](flecs::entity e) { systems_.push_back(e.id()); });
    for (flecs::entity_t id : systems_)
        if (const ecs_system_t* system = ecs_system_get(world, id))
            TakeSeconds(system);
    lastStep_ = ecs_get_world_info(world)->frame_count_total;
}

void SystemTimeSampler::sample(flecs::world& world) {
    if (!active_)
        return;
    const int64_t step = ecs_get_world_info(world)->frame_count_total;
    const int64_t steps = step - lastStep_;
    if (steps <= 0)
        return;
    lastStep_ = step;

    rows_.clear();
    collisionMs_ = 0.f;
    for (flecs::entity_t id : systems_) {
        const ecs_system_t* system = ecs_system_get(world, id);
        if (!system)
            continue;
        const float seconds = TakeSeconds(system);
        if (seconds <= 0.f)
            continue;

        const std::string_view name = NameOf(world, id);
        const std::string_view phase = NameOf(world, ecs_get_target(world, id, EcsDependsOn, 0));
        SystemTimeRow row;
        row.name = name.empty() ? std::string(phase) + " (unnamed)" : std::string(name);
        row.msPerStep = seconds * 1000.f / static_cast<float>(steps);
        row.collision = name == "BulletHitSystem" || (phase == "PhaseCollision" && name != "SpawnDirectorSystem");
        if (row.collision)
            collisionMs_ += row.msPerStep;
        rows_.push_back(std::move(row));
    }
    std::sort(rows_.begin(), rows_.end(), [](const SystemTimeRow& a, const SystemTimeRow& b) {
        return a.msPerStep != b.msPerStep ? a.msPerStep > b.msPerStep : a.name < b.name;
    });
}

#endif // SPACEVIVOR_DEVTOOL
