#pragma once
#include "flecs.h"

// Immediate-mode ImGui upgrade cards overlay.
// update() is called each frame from UpdateFrameUi() in main_loop.cpp,
// inside the open ImGui frame.
class ImGuiUpgradeCards {
public:
    void setWorld(flecs::world* world);
    void update();

private:
    void requestCardClick(int idx);

    flecs::world* world_ = nullptr;
    bool visible_ = false;
};

extern ImGuiUpgradeCards gImGuiUpgradeCards;
