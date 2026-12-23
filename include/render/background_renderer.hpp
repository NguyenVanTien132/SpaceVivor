#pragma once

#include <raylib.h>

// Pixel-art backdrop for the 960x540 game grid: a fixed dithered nebula (it does not
// scroll, so it never shimmers) plus two twinkling star layers that drift at different
// speeds for depth, with sparse dim landmarks (planets, stars, dead hulls) between them on a slower parallax plane. Drawn in screen space, before the world's BeginMode2D pass.
// Nebula art is a single 960x540 image. Missing textures leave the flat clear colour visible.

// Load the nebula variants and the star sheet from assets/art/background/.
void LoadBackground();

// Free the textures. Call at shutdown before CloseWindow.
void UnloadBackground();

// Pick a new nebula colour (violet, teal or indigo) at random. Called once per run.
void RollBackdropVariant();

// Scale the backdrop to cover dest, or extend its edges for a widened gameplay target.
// camX/camY are the camera target in world units for parallax.
void DrawBackdrop(Rectangle dest, float camX, float camY, float timeSeconds, bool extendWidth = false);
