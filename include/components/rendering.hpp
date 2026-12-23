#pragma once

#include <cstdint>

struct RenderComponent {
    float size = 10.f;
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

struct SpriteComponent {
    uint8_t type = 0; // SpriteType
    uint8_t variant = 0; // hostile bullets: 0 crimson (ranged enemy), 1 magenta (boss), 2 violet (mutated ranged)
};
