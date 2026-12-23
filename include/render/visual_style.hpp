#pragma once
#include <raylib.h>

namespace visual {
inline constexpr Color Ink{8, 17, 29, 255};
inline constexpr Color Paper{241, 237, 226, 255};
inline constexpr Color Muted{179, 193, 208, 255};
inline constexpr Color Orange{255, 196, 119, 255};
inline constexpr Color Teal{128, 224, 198, 255};
Font FontRegular();
// Pixelify Sans rasterised at exactly px pixels, nearest-filtered. Draw it at px * SpriteUnitsPerTexel() world units.
Font PixelFont(int px);
Font BodyFont();
void UnloadFonts();
void Text(const char* text, float x, float y, float size, Color color = Paper);
float TextWidth(const char* text, float size);
void Panel(Rectangle bounds, bool active = false);
// The only code-drawn effect: a circle (or arc) marking the true area of a
// pending or sonic-wave hit. A dark underlay keeps it readable on any backdrop;
// pulse/fade goes in tone.a.
void AreaTelegraph(Vector2 center, float radius, Color tone, float startDeg = 0.f, float endDeg = 360.f);
// Explosion from the shared physical-explosion atlas; progress runs 0..1.
void Blast(Vector2 center, float radius, float progress, Color tone);
} // namespace visual
