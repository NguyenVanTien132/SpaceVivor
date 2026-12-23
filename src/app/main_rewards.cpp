#include "main_rewards.hpp"

#include <algorithm>
#include <iostream>
#include <string>

#include "components/gameplay.hpp"
#include "components/tags.hpp"
#include "progression/progression_service.hpp"

void flushPendingPostMatchReward(flecs::world& world) {
    world.query_builder<ResultSnapshot, const ResultScreenState>().with<PlayerTag>().build().each(
        [&world](ResultSnapshot& snap, const ResultScreenState& rs) {
            (void)rs;
            if (snap.rewardApplied)
                return;

            if (gProgressionService.awardPostMatch(world, snap))
                snap.rewardApplied = true;
        });
}

void handlePostMatchReward(flecs::world& world) {
    world.query_builder<const ResultScreenState, const ResultSnapshot>().with<PlayerTag>().build().each(
        [&world](const ResultScreenState& rs, const ResultSnapshot& snap) {
            if (rs.active && !snap.rewardApplied)
                flushPendingPostMatchReward(world);
        });
}
