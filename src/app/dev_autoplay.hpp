#pragma once

#include <flecs.h>

// Dev bot: `--autoplay [--autoplay-speed N] [--autoplay-seconds S]` plays a run by
// injecting keyboard actions and saves named screenshots (out/capture/auto-*.png)
// at interesting moments. The save/ folder is backed up and restored.
#ifdef SPACEVIVOR_EMBEDDED_ASSETS
inline void DevAutoplayInit(int, char**) {}
inline bool DevAutoplayActive() { return false; }
inline int DevAutoplaySteps() { return 1; }
inline void DevAutoplayTick(flecs::world&) {}
inline bool DevAutoplayWantsQuit() { return false; }
inline void DevAutoplayReleaseQueries() {}
inline void DevAutoplayRestoreSave() {}
#else
void DevAutoplayInit(int argc, char** argv);
bool DevAutoplayActive();
int DevAutoplaySteps();                    // world steps per rendered frame
void DevAutoplayTick(flecs::world& world); // after input poll, before world progress
bool DevAutoplayWantsQuit();
void DevAutoplayReleaseQueries(); // before the world is destroyed
void DevAutoplayRestoreSave();    // after shutdown (shutdown may write save/)
#endif
