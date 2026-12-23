#pragma once
#include "flecs.h"

// Immediate-mode ImGui pause menu.
// Draws inside the ImGui frame already opened each tick (rlImGuiBeginDelta).
// Non-modal: gameplay is frozen by the state machine (world.progress skipped),
// not by input capture.
class ImGuiPauseMenu {
public:
    void setWorld(flecs::world* world) { world_ = world; }
    void show();
    void hide();
    bool isOpen() const { return open_; }
    void draw(); // call each paused frame, inside the open ImGui frame

private:
    flecs::world* world_ = nullptr;
    bool open_ = false;
    bool openingShortcut_ = false;
    bool showAbandonConfirm_ = false;
    float appearT_ = 0.f; // fade-in easing clock, reset on show()
};

extern ImGuiPauseMenu gImGuiPauseMenu;
