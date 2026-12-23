#include "render/menu_background.hpp"
#include "render/background_renderer.hpp"
#include <raylib.h>

void DrawMenuBackground(float) {
    DrawBackdrop({0.f, 0.f, static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())}, 0.f, 0.f,
                 static_cast<float>(GetTime()));
}
