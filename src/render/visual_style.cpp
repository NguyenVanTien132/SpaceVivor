#include "render/visual_style.hpp"
#include "render/sprite_renderer.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_map>
namespace visual {
namespace {
Font font{};
// One font per whole pixel size, loaded on first use by PixelFont().
std::unordered_map<int, Font> pixelFonts;
}
Font FontRegular() {
    if (!font.texture.id && FileExists("assets/fonts/PixelifySans.ttf")) {
        font = LoadFontEx("assets/fonts/PixelifySans.ttf", 64, nullptr, 0);
        if (font.texture.id)
            SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    }
    return font.texture.id ? font : GetFontDefault();
}
Font PixelFont(int px) {
    // One crisp bitmap-style font per whole pixel size, point-filtered, drawn at size = px * units-per-texel.
    auto it = pixelFonts.find(px);
    if (it == pixelFonts.end()) {
        Font f{};
        if (FileExists("assets/fonts/PixelifySans.ttf")) {
            f = LoadFontEx("assets/fonts/PixelifySans.ttf", px, nullptr, 0);
            if (f.texture.id)
                SetTextureFilter(f.texture, TEXTURE_FILTER_POINT);
        }
        it = pixelFonts.emplace(px, f).first;
    }
    return it->second.texture.id ? it->second : FontRegular();
}
Font BodyFont() {
    return FontRegular();
}
void UnloadFonts() {
    if (font.texture.id)
        UnloadFont(font);
    font = {};
    for (auto& [px, f] : pixelFonts) {
        (void)px;
        if (f.texture.id)
            UnloadFont(f);
    }
    pixelFonts.clear();
}
void Text(const char* text, float x, float y, float size, Color color) {
    DrawTextEx(FontRegular(), text, {x, y}, size, .5f, color);
}
float TextWidth(const char* text, float size) {
    return MeasureTextEx(FontRegular(), text, size, .5f).x;
}
void Panel(Rectangle r, bool active) {
    DrawRectangleRec(r, {16, 28, 43, 245});
    DrawRectangleLinesEx(r, 1, active ? Color{255, 196, 119, 255} : Color{90, 111, 136, 255});
    DrawRectangleRec({r.x + 1, r.y + r.height - 3, r.width - 2, 2}, {7, 15, 26, 255});
}
namespace {
constexpr Color kUnderlay{5, 13, 25, 235};
}
void AreaTelegraph(Vector2 center, float radius, Color tone, float startDeg, float endDeg) {
    if (radius <= 1.f)
        return;
    const int segments = std::max(6, static_cast<int>((endDeg - startDeg) / 5.f));
    DrawRing(center, std::max(0.f, radius - 3.4f), radius, startDeg, endDeg, segments, Fade(kUnderlay, tone.a / 255.f));
    DrawRing(center, std::max(0.f, radius - 2.4f), radius - .7f, startDeg, endDeg, segments, tone);
}
void Blast(Vector2 center, float radius, float progress, Color tone) {
    DrawPhysicalBlast(center, std::max(0.f, radius), std::clamp(progress, 0.f, 1.f), tone.a);
}
} // namespace visual
