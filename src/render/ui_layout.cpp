#include "render/ui_layout.hpp"

UiLayout UiLayout::FromClientSize(int width, int height) {
    const DisplayCanvas canvas = DisplayCanvas::FromClientSize(width, height);
    UiLayout layout;
    layout.viewport = canvas.viewport;
    layout.scale = canvas.viewport.width / kDesignWidth;
    return layout;
}

Vector2 UiLayout::point(float x, float y) const {
    return {viewport.x + x * scale, viewport.y + y * scale};
}

Vector2 UiLayout::center() const {
    return point(kDesignWidth * 0.5f, kDesignHeight * 0.5f);
}

Vector2 UiLayout::size(float width, float height) const {
    return {width * scale, height * scale};
}
