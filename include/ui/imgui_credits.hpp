#pragma once

// Immediate-mode ImGui credits screen.
// Draws inside the ImGui frame already opened each tick (rlImGuiBeginDelta).
class ImGuiCredits {
public:
    void show();
    void hide();
    bool isOpen() const { return open_; }
    void draw(); // call each frame if open, inside the open ImGui frame

private:
    bool open_ = false;
};

extern ImGuiCredits gImGuiCredits;
