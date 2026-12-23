#pragma once

#include <raylib.h>

struct DisplayCanvas {
    static constexpr int kReferenceWidth = 1280;
    static constexpr int kReferenceHeight = 720;
    static constexpr int kWidth = 1920;
    static constexpr int kHeight = 1080;
    // The pixel grid the world, the HUD and the backdrop are drawn on before magnification.
    static constexpr int kPixelGridWidth = 960;
    static constexpr int kPixelGridHeight = 540;

    Rectangle viewport = {0.f, 0.f, static_cast<float>(kWidth), static_cast<float>(kHeight)};
    float scale = 1.f;

    static DisplayCanvas FromClientSize(int width, int height);
    bool isDrawable() const;
};
