#include "window_appearance.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>

void EnableDarkTitleBar(void* windowHandle) {
    const BOOL darkMode = TRUE;
    DwmSetWindowAttribute(static_cast<HWND>(windowHandle), DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));
}
