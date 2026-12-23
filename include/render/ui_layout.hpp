#pragma once

#include "render/display_canvas.hpp"

// Maps the 1280x720 UI design space into the same letterboxed viewport as the
// game render target.  UI must never use the black bars as interactive space.
struct UiLayout {
    static constexpr float kDesignWidth = 1280.f;
    static constexpr float kDesignHeight = 720.f;

    Rectangle viewport = {};
    float scale = 1.f;

    static UiLayout FromClientSize(int width, int height);
    Vector2 point(float x, float y) const;
    Vector2 center() const;
    Vector2 size(float width, float height) const;
};
