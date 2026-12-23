#pragma once

// Window presentation preference persisted separately from gameplay data.
enum class DisplayMode {
    ResizableWindow,
    Borderless,
    Fullscreen,
};

DisplayMode LoadDisplayMode();
void SaveDisplayMode(DisplayMode mode);
void ApplyDisplayMode(DisplayMode mode);
// Window-state changes are applied before BeginDrawing(), never while ImGui is
// submitting the current frame.
void RequestDisplayMode(DisplayMode mode);
void ApplyPendingDisplayMode();

