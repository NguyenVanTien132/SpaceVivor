#pragma once

// Debug-only gameplay switches are kept in one small shared state so damage
// systems do not need to depend on the ImGui debug panel implementation.
inline bool gDevToolPlayerInvincible = false;

#ifdef SPACEVIVOR_DEVTOOL
// Stable-scene switches for A/B comparisons. Hold fire stops every player shot.
// Stop director stops enemy, boss and pickup spawns and the ambient asteroids and black holes.
inline bool gDevToolHoldFire = false;
inline bool gDevToolStopDirector = false;
// Engine trails off: no plumes behind ships and no embers dropped or drawn, to measure what they cost.
inline bool gDevToolEngineTrailOff = false;
#endif
