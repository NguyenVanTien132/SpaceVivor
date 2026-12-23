#include "render/display_canvas.hpp"

#include <algorithm>

DisplayCanvas DisplayCanvas::FromClientSize(int width, int height) {
    DisplayCanvas canvas;
    width = std::max(width, 0);
    height = std::max(height, 0);
    if (width == 0 || height == 0) {
        canvas.viewport = {};
        canvas.scale = 0.f;
        return canvas;
    }
    canvas.scale = std::min(static_cast<float>(width) / kWidth, static_cast<float>(height) / kHeight);
    canvas.viewport.width = kWidth * canvas.scale;
    canvas.viewport.height = kHeight * canvas.scale;
    canvas.viewport.x = (width - canvas.viewport.width) * 0.5f;
    canvas.viewport.y = (height - canvas.viewport.height) * 0.5f;
    return canvas;
}

bool DisplayCanvas::isDrawable() const {
    return scale > 0.f && viewport.width > 0.f && viewport.height > 0.f;
}
