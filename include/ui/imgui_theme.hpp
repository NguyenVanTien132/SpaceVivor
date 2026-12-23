#pragma once
#include "imgui.h"
#include "render/ui_layout.hpp"
#include <raylib.h>
struct PlayerWeapons;

// Central ImGui visual language for SpaceVivor menus. Applies one shared
// style (rounding, spacing, base button ramp) so every screen matches instead
// of re-declaring inline colors. Call once after rlImGuiSetup().
void SetupImGuiTheme();
// Rebuild the style from its unscaled baseline for the current client size.
// Call once per ImGui frame after rlImGuiBeginDelta().
void UpdateImGuiLayout();

// Canonical semantic colors — reuse these instead of hardcoding ImVec4 literals.
namespace UiTheme {
// Approved desktop canvas. Positions/sizes are logical 1280x720 units.
inline constexpr ImU32 Paper = IM_COL32(241, 237, 226, 255);
inline constexpr ImU32 Muted = IM_COL32(179, 193, 208, 255);
inline constexpr ImU32 Amber = IM_COL32(255, 196, 119, 255);
inline constexpr ImU32 Mint = IM_COL32(128, 224, 198, 255);
inline constexpr ImU32 Violet = IM_COL32(186, 172, 255, 255);
inline constexpr ImU32 Coral = IM_COL32(255, 130, 123, 255);
void SetFonts(ImFont* display, ImFont* body);
class Canvas {
public:
    explicit Canvas(const char* id, float dim = .35f, bool navigation = true);
    ~Canvas();
    ImVec2 point(float x, float y) const;
    void text(float x, float y, float size, ImU32 color, const char* label, float wrap = 0, bool heading = false) const;
    void rect(float x, float y, float w, float h, ImU32 fill, ImU32 edge = 0, float thickness = 1) const;
    void line(float x, float y, float x2, float y2, ImU32 color, float thickness = 1) const;
    void image(Texture2D texture, float x, float y, float w, float h, float angle = 0, Rectangle source = {},
               ImU32 tint = IM_COL32(255, 255, 255, 255)) const;
    bool button(const char* id, const char* label, float x, float y, float w, float h, bool primary = false,
                bool selected = false, bool enabled = true, float font = 17, bool glass = false) const;
    void title(const char* title, const char* subtitle, int ec = -1) const;
    bool back() const;
    bool rimClicked() const;
    const char* windowId = nullptr;
    UiLayout layout;
    ImDrawList* draw = nullptr;
};
void Inventory(const Canvas& canvas, const PlayerWeapons& weapons, float x, float y, float width, float slot = 42);
// A short fade on entry/re-entry; blocks clicks while the destination settles.
class ScreenTransition {
public:
    explicit ScreenTransition(const char* screen);
    ~ScreenTransition();

private:
    float progress_ = 1.f;
};
inline constexpr ImVec4 kAccentTeal = {0.20f, 0.70f, 0.70f, 1.f};
inline constexpr ImVec4 kAccentGold = {0.89f, 0.78f, 0.51f, 1.f};
inline constexpr ImVec4 kDangerRed = {0.90f, 0.35f, 0.35f, 1.f};
inline constexpr ImVec4 kFocusBg = {0.20f, 0.40f, 0.40f, 0.85f};
inline constexpr ImVec4 kUnfocusBg = {0.10f, 0.10f, 0.10f, 0.80f};
} // namespace UiTheme
