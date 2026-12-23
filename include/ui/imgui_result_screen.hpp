#pragma once
#include "flecs.h"

// Immediate-mode ImGui result screen (solo).
// update() is called each frame from HandleResultScreenTail() in main_loop.cpp,
// inside the open ImGui frame.
class ImGuiResultScreen {
public:
    void setWorld(flecs::world* world) { world_ = world; }
    void update(); // queries ResultScreenState; draws if active

private:
    void setFlag(bool restart, bool mainMenu);

    flecs::world* world_ = nullptr;
    bool visible_ = false;
    float showTimer_ = 0.f;
    float countT_ = 0.f;        // count-up animation clock, reset on appear
    bool pendingJuice_ = false; // fire shake+sound once, after snapshot read
};

extern ImGuiResultScreen gImGuiResultScreen;
