#pragma once

// Dev tooling for before/after visual review: F10 saves the composed frame to
// out/capture/shot-NNN.png; `--frame-log <file.csv>` records per-frame timing.
#ifdef SPACEVIVOR_EMBEDDED_ASSETS
inline void DevCaptureInit(int, char**) {}
inline void DevCaptureFrameStart() {}
inline void DevCaptureBeforePresent() {}
inline void DevCaptureShutdown() {}
#else
void DevCaptureInit(int argc, char** argv);
void DevCaptureFrameStart();
void DevCaptureBeforePresent();
void DevCaptureShutdown();

// Save the next presented frame as out/capture/<name>.png (used by dev autoplay).
void DevCaptureRequest(const char* name);
#endif
