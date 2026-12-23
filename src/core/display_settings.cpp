#include "core/display_settings.hpp"
#include "render/display_canvas.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>

#include <nlohmann/json.hpp>
#include <raylib.h>

namespace {
constexpr const char* kSettingsPath = "save/settings.json";
std::optional<DisplayMode> gPendingDisplayMode;

const char* ToToken(DisplayMode mode) {
    switch (mode) {
    case DisplayMode::ResizableWindow:
        return "resizable_window";
    case DisplayMode::Borderless:
        return "borderless";
    case DisplayMode::Fullscreen:
        return "fullscreen";
    }
    return "resizable_window";
}

nlohmann::json ReadSettings() {
    std::ifstream f(kSettingsPath);
    if (!f.is_open())
        return nlohmann::json::object();

    nlohmann::json settings;
    try {
        f >> settings;
    } catch (const std::exception& ex) {
        std::cerr << "[Display] " << kSettingsPath << " parse error: " << ex.what() << '\n';
        return nlohmann::json::object();
    }
    return settings.is_object() ? settings : nlohmann::json::object();
}

// Largest whole multiple of the 960x540 game grid that fits the monitor, leaving
// room for the title bar and taskbar. Never smaller than 1x.
int DefaultWindowScale(int monitor) {
    constexpr int kGridW = DisplayCanvas::kPixelGridWidth, kGridH = DisplayCanvas::kPixelGridHeight;
    constexpr int kChromeMargin = 80;
    int scale = 1;
    while ((scale + 1) * kGridW <= GetMonitorWidth(monitor) &&
           (scale + 1) * kGridH <= GetMonitorHeight(monitor) - kChromeMargin)
        ++scale;
    return scale;
}

void SetMonitorSize() {
    const int monitor = GetCurrentMonitor();
    SetWindowSize(GetMonitorWidth(monitor), GetMonitorHeight(monitor));
    const Vector2 position = GetMonitorPosition(monitor);
    SetWindowPosition(static_cast<int>(position.x), static_cast<int>(position.y));
}

} // namespace

DisplayMode LoadDisplayMode() {
    const nlohmann::json settings = ReadSettings();
    if (!settings.contains("display_mode") || !settings["display_mode"].is_string())
        return DisplayMode::ResizableWindow;

    const std::string mode = settings["display_mode"].get<std::string>();
    if (mode == "resizable_window" || mode == "resizable_borderless")
        return DisplayMode::ResizableWindow;
    if (mode == "borderless")
        return DisplayMode::Borderless;
    if (mode == "fullscreen")
        return DisplayMode::Fullscreen;
    return DisplayMode::ResizableWindow;
}

void SaveDisplayMode(DisplayMode mode) {
    nlohmann::json settings = ReadSettings();
    settings["display_mode"] = ToToken(mode);

    // A build run from source has no save/ folder until the first profile save.
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(kSettingsPath).parent_path(), ec);
    std::ofstream f(kSettingsPath);
    if (!f.is_open()) {
        std::cerr << "[Display] cannot write " << kSettingsPath << '\n';
        return;
    }
    f << settings.dump(2);
}

void ApplyDisplayMode(DisplayMode mode) {
    // Restore while the current window still has native resize support. Without
    // this, selecting Resizable Window from a maximized window can leave it
    // maximized instead of returning to the promised centered default size.
    if (IsWindowMaximized())
        RestoreWindow();
    ClearWindowState(FLAG_FULLSCREEN_MODE | FLAG_BORDERLESS_WINDOWED_MODE | FLAG_WINDOW_RESIZABLE |
                     FLAG_WINDOW_UNDECORATED);
    if (mode == DisplayMode::ResizableWindow) {
        SetWindowState(FLAG_WINDOW_RESIZABLE);
        SetWindowMinSize(DisplayCanvas::kPixelGridWidth, DisplayCanvas::kPixelGridHeight);
        const int monitor = GetCurrentMonitor();
        const int scale = DefaultWindowScale(monitor);
        const int w = DisplayCanvas::kPixelGridWidth * scale, h = DisplayCanvas::kPixelGridHeight * scale;
        SetWindowSize(w, h);
        const Vector2 position = GetMonitorPosition(monitor);
        SetWindowPosition(static_cast<int>(position.x) + (GetMonitorWidth(monitor) - w) / 2,
                          static_cast<int>(position.y) + (GetMonitorHeight(monitor) - h) / 2);
        return;
    }
    SetMonitorSize();
    SetWindowState(mode == DisplayMode::Borderless ? FLAG_BORDERLESS_WINDOWED_MODE : FLAG_FULLSCREEN_MODE);
}

void RequestDisplayMode(DisplayMode mode) {
    gPendingDisplayMode = mode;
}

void ApplyPendingDisplayMode() {
    if (!gPendingDisplayMode)
        return;
    const DisplayMode mode = *gPendingDisplayMode;
    gPendingDisplayMode.reset();
    ApplyDisplayMode(mode);
}

