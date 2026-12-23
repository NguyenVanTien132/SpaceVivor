#pragma once

// The selected space illustration, shared with gameplay. The texture is owned
// by background_renderer; this module frames it behind menu UI.

// Draw the backdrop filling the window; dt is reserved for this existing API.
void DrawMenuBackground(float dt);
