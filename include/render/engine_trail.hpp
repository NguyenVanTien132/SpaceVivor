#pragma once

#include <cstdint>

// Engine embers left in space behind a ship: one shared ring store for every hull.
// Pure logic (no GL, no ECS) so the emit cadence and the store are unit-testable;
// drawing stays in world_renderer.cpp.

// One way of dropping embers.
struct TrailStyle {
    float interval;  // seconds between two embers of one socket
    float life;      // seconds
    float scale0, scale1;
    uint8_t alpha0;
    bool over;       // true: drawn over the world sprites (player dash)
};

struct TrailPuff {
    float x, y, angleDeg, born, life, scale0, scale1;
    uint32_t seed;
    uint8_t look;    // which plume art the ember uses
    uint8_t alpha0;
    bool over;
};

constexpr int kTrailPuffCapacity = 1024;

void ClearEngineTrail();
// True once per `interval` of [prevTime, now). The phase comes from `phaseSeed`, so sockets and ships
// sharing a clock do not drop embers in lockstep, and no per-ship timer is needed.
bool TrailEmitDue(float prevTime, float now, float interval, uint32_t phaseSeed);
// A full store overwrites its oldest ember.
void AddTrailPuff(const TrailPuff& puff);
const TrailPuff* TrailPuffBegin();
// Slots ever written, at most kTrailPuffCapacity; some may hold expired embers.
int TrailPuffSlots();
int CountLiveTrailPuffs(float now);
