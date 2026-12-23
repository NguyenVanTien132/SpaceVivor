#pragma once

#include <cstdint>
#include <vector>

// Carried gems keep their pool reservation until returned or the run resets.
// This preserves the exact gem values even when the gem pool is full.
struct CollectorState {
    bool fleeing = false;
    std::vector<uint64_t> gems;
};

struct BossCollectorState {
    bool released = false;
};
