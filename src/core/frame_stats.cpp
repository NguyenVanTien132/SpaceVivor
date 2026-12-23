// WIN32_LEAN_AND_MEAN + NOMINMAX must be defined before <windows.h>
// to avoid symbol conflicts with raylib.h (Rectangle, CloseWindow, etc.)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include "core/frame_stats.hpp"

FrameStats gFrameStats;

void sampleRAM() {
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        gFrameStats.ramUsedMB = pmc.WorkingSetSize / (1024 * 1024);
}
