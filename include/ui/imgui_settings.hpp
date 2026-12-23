#pragma once

// Immediate-mode ImGui settings screen.
// Draws inside the ImGui frame already opened each tick (rlImGuiBeginDelta).
class ImGuiSettings {
public:
    void show();
    void hide();
    bool isOpen() const { return open_; }
    // True for one frame after settings closes via ESC — lets callers skip their own ESC handling
    bool wasJustClosed() const { return wasJustClosed_; }
    void draw();                                  // call each frame if open, inside the open ImGui frame
    void tickClosed() { wasJustClosed_ = false; } // call each frame when not open

private:
    bool open_ = false;
    bool wasJustClosed_ = false;
    bool audioDirty_ = false;
    float masterVol_ = 1.f;
    float sfxVol_ = 1.f;
    float musicVol_ = 0.6f;
    int displayMode_ = 0;
};

extern ImGuiSettings gImGuiSettings;
