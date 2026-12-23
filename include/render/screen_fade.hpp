#pragma once

// Lightweight full-screen fade overlay. On a game-state change the screen starts
// black and fades to clear ("fade from black"), turning hard scene cuts into a
// short transition without deferring the state switch itself.

// Start a fade-from-black. alpha jumps to 1 and decays to 0 over `duration`.
void TriggerScreenFade(float duration = 0.35f);

// Fade the current scene to black. The caller can wait for full opacity before
// switching scenes, then call TriggerScreenFade() to reveal the next scene.
void TriggerScreenFadeToBlack(float duration = 0.35f);
bool IsScreenFadeOpaque();

// Advance the fade timer one frame.
void UpdateScreenFade(float dt);

// Draw the black overlay at the current alpha. Call last, over everything.
void DrawScreenFade(int screenW, int screenH);

// Clear fade state on game reset.
void ResetScreenFade();
