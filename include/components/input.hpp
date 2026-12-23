#pragma once

struct InputComponent {
    // Movement intent: each axis in [-1, +1]. Systems read these, never raw keys.
    float moveX = 0.f;
    float moveY = 0.f;

    // One-shot action flags (true for exactly one frame when key is pressed).
    bool dashPressed = false;
    bool selectCard1 = false;
    bool selectCard2 = false;
    bool selectCard3 = false;
    bool cycleFocus = false;
    bool confirmCard = false;
    bool skipBatch = false;

    // Dash input buffer: counts down from dashBufferWindow to 0.
    // Movement system checks this to fire Dash even when the key was pressed
    // slightly before cooldown completed.
    float dashBufferTimer = 0.f;

    // Player-ship ability is a one-frame event, gated by the gameplay input
    // router so it cannot leak through pause, settings, or upgrade-card input.
    bool abilityPressed = false;
};
