#pragma once

#ifdef SPACEVIVOR_DEVTOOL

#include "flecs.h"

#include <cstdint>
#include <string>
#include <vector>

struct SystemTimeRow {
    std::string name;
    float msPerStep = 0.f;
    bool collision = false; // hash rebuild, crowd separation or bullet hits
};

// Per-system cost from flecs' own timers, which run only while the sampler is active.
class SystemTimeSampler {
public:
    void setActive(flecs::world& world, bool on);
    bool active() const { return active_; }

    // Averages the steps since the last call. Without new steps the last rows stay.
    void sample(flecs::world& world);

    const std::vector<SystemTimeRow>& rows() const { return rows_; }
    float collisionMs() const { return collisionMs_; }

private:
    bool active_ = false;
    int64_t lastStep_ = 0;
    std::vector<flecs::entity_t> systems_;
    std::vector<SystemTimeRow> rows_;
    float collisionMs_ = 0.f;
};

#endif // SPACEVIVOR_DEVTOOL
