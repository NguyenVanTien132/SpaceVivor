#pragma once

#include <cstddef>

// Metrics collected outside world.progress() and displayed in the debug overlay.
struct FrameStats {
    float ecsTimeMs = 0.f;
    size_t ramUsedMB = 0;
};

extern FrameStats gFrameStats;

// Queries process RAM via Windows PSAPI. Defined in frame_stats.cpp.
// The main loop calls it once every 60 frames and only while a run is being played, so
// ramUsedMB is 0 before the first run and keeps its last value in the menu and while paused.
void sampleRAM();
