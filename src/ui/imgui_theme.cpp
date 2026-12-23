#include "systems/audio_system.hpp"
#include "ui/imgui_theme.hpp"
#include <algorithm>
#include <unordered_map>
#include <string>
#include <cmath>
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "render/ui_textures.hpp"
#include "render/render_helpers.hpp"
#include <array>

namespace {
ImFont* displayFont = nullptr;
ImFont* bodyFont = nullptr;
struct CanvasButtonRect {
    ImVec2 min{}, max{};
};
std::unordered_map<std::string, CanvasButtonRect> gCanvasButtonRects;
int gCanvasButtonRectFrame = -1;
std::string CanvasButtonKey(const char* canvasId, const char* itemId) {
    return std::string(canvasId ? canvasId : "") + "/" + (itemId ? itemId : "");
}
} // namespace
void UiTheme::SetFonts(ImFont* display, ImFont* body) {
    displayFont = display;
    bodyFont = body;
}
UiTheme::Canvas::Canvas(const char* id, float dim, bool navigation)
    : windowId(id), layout(UiLayout::FromClientSize(GetScreenWidth(), GetScreenHeight())) {
    ImGui::SetNextWindowPos({layout.viewport.x, layout.viewport.y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({layout.viewport.width, layout.viewport.height}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::Begin(id, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar |
                     (navigation ? 0 : ImGuiWindowFlags_NoNav));
    ImGui::PopStyleVar(2); // Keep canvas geometry local; nested modals need normal padding.
    draw = ImGui::GetWindowDrawList();
    rect(0, 0, 1280, 720, IM_COL32(7, 13, 23, (int)(255 * dim)));
}
UiTheme::Canvas::~Canvas() {
    ImGui::End();
}
ImVec2 UiTheme::Canvas::point(float x, float y) const {
    // Whole screen pixels: flat panel edges and lines stay crisp instead of anti-aliased.
    auto p = layout.point(x, y);
    return {std::round(p.x), std::round(p.y)};
}
void UiTheme::Canvas::text(float x, float y, float size, ImU32 color, const char* label, float wrap,
                           bool heading) const {
    auto* font = heading ? displayFont : bodyFont;
    if (!font)
        font = ImGui::GetFont();
    draw->AddText(font, std::max(12.f, std::round(size * layout.scale)), point(x, y), color, label, nullptr,
                  wrap * layout.scale);
}
void UiTheme::Canvas::rect(float x, float y, float w, float h, ImU32 fill, ImU32 edge, float thickness) const {
    auto a = point(x, y), b = point(x + w, y + h);
    if (fill)
        draw->AddRectFilled(a, b, fill);
    if (edge)
        draw->AddRect(a, b, edge, 0, 0, std::max(1.f, std::round(thickness * layout.scale)));
}
void UiTheme::Canvas::line(float x, float y, float x2, float y2, ImU32 c, float t) const {
    draw->AddLine(point(x, y), point(x2, y2), c, std::max(1.f, std::round(t * layout.scale)));
}
void UiTheme::Canvas::image(Texture2D t, float x, float y, float w, float h, float angle, Rectangle source,
                            ImU32 tint) const {
    if (!t.id)
        return;
    const float cx = x + w * .5f, cy = y + h * .5f, a = angle * DEG2RAD;
    auto corner = [&](float dx, float dy) {
        return point(cx + dx * std::cos(a) - dy * std::sin(a), cy + dx * std::sin(a) + dy * std::cos(a));
    };
    if (source.width <= 0 || source.height <= 0)
        source = {0, 0, (float)t.width, (float)t.height};
    const float u = source.x / t.width, v = source.y / t.height, du = source.width / t.width,
                dv = source.height / t.height;
    draw->AddImageQuad((ImTextureID)(intptr_t)t.id, corner(-w * .5f, -h * .5f), corner(w * .5f, -h * .5f),
                       corner(w * .5f, h * .5f), corner(-w * .5f, h * .5f), {u, v}, {u + du, v}, {u + du, v + dv},
                       {u, v + dv}, tint);
}
bool UiTheme::Canvas::button(const char* id, const char* label, float x, float y, float w, float h, bool primary,
                             bool selected, bool enabled, float font, bool glass) const {
    if (layout.scale <= 0)
        return false;
    ImGui::SetCursorScreenPos(point(x, y));
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(id, {w * layout.scale, h * layout.scale}, ImGuiButtonFlags_EnableNav);
    const int frame = ImGui::GetFrameCount();
    if (gCanvasButtonRectFrame != frame) {
        gCanvasButtonRects.clear();
        gCanvasButtonRectFrame = frame;
    }
    gCanvasButtonRects[CanvasButtonKey(windowId, id)] = {ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
    const bool hover = ImGui::IsItemHovered(), active = ImGui::IsItemActive(), focused = ImGui::IsItemFocused();
    ImGui::EndDisabled();
    static ImGuiID lastHover = 0;
    static int lastHoverFrame = -2;
    if (enabled && (hover || (focused && ImGui::GetIO().NavVisible))) {
        const ImGuiID current = ImGui::GetID(id);
        if (lastHover != current || lastHoverFrame < ImGui::GetFrameCount() - 1)
            PlayInterfaceSound(SoundID::kUiHover);
        lastHover = current;
        lastHoverFrame = ImGui::GetFrameCount();
    }
    if (pressed && enabled)
        PlayInterfaceSound(SoundID::kUiClick);
    ImU32 fill = primary ? Amber : selected ? IM_COL32(42, 56, 70, 255) : IM_COL32(21, 33, 48, 255);
    ImU32 edge = primary ? IM_COL32(255, 221, 169, 255) : selected || hover ? Amber : IM_COL32(97, 117, 139, 255);
    if (hover && enabled)
        fill = primary ? IM_COL32(255, 218, 170, 255) : IM_COL32(39, 56, 74, 255);
    if (active && enabled)
        fill = primary ? IM_COL32(202, 154, 93, 255) : IM_COL32(28, 42, 58, 255);
    if (!enabled) {
        fill = IM_COL32(23, 32, 45, 255);
        edge = IM_COL32(57, 71, 88, 255);
    }
    if (glass) {
        // Translucent plate over the scene, with a stable reading plane for content.
        fill = (fill & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 210);
    }
    rect(x, y, w, h, fill, edge);
    rect(x + 1, y + h - 3, w - 2, 2, primary ? IM_COL32(190, 136, 71, 255) : IM_COL32(7, 15, 26, glass ? 90 : 255));
    if (selected)
        rect(x, y, 3, h, Amber);
    if (focused && enabled) {
        rect(x + 4, y + 4, w - 8, h - 8, 0, IM_COL32(255, 221, 169, 255));
    }
    const float labelSize = std::max(font, 12.f / layout.scale);
    text(x + 16, y + (h - labelSize) * .5f - 1, labelSize,
         !enabled  ? IM_COL32(131, 145, 163, 255)
         : primary ? IM_COL32(16, 23, 34, 255)
                   : Paper,
         label, 0, true);
    return pressed && enabled;
}
void UiTheme::Canvas::title(const char* name, const char* subtitle, int ec) const {
    text(42, 24, 34, Paper, name, 0, true);
    text(42, 71, 15, Muted, subtitle);
    if (ec >= 0) {
        rect(1090, 28, 148, 46, IM_COL32(17, 28, 41, 255), IM_COL32(82, 100, 121, 255));
        text(1105, 38, 22, Amber, TextFormat("%d", ec), 0, true);
        text(1205, 43, 12, Muted, "EC");
    }
}
bool UiTheme::Canvas::back() const {
    line(42, 656, 1238, 656, IM_COL32(89, 107, 128, 255));
    text(850, 677, 13, Muted, "Tab  Navigate     Enter  Select");
    return button("##back", "Esc   Back", 42, 669, 115, 40, false, false, true, 15);
}
bool UiTheme::Canvas::rimClicked() const {
    if (!ImGui::IsMouseClicked(0) || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) ||
        ImGui::IsAnyItemActive())
        return false;
    const float x = (ImGui::GetIO().MousePos.x - layout.viewport.x) / layout.scale;
    return x < 24 || x > 1256;
}
void UiTheme::Inventory(const Canvas& c, const PlayerWeapons& pw, float x, float y, float width, float slot) {
    std::array<WeaponInstance, kMaxWeaponSlots> groups{};
    int count = 0;
    for (int i = 0; i < pw.count; i++) {
        const auto& w = pw.slots[i];
        if (w.defId < 0)
            continue;
        int j = 0;
        while (j < count && groups[j].defId != w.defId)
            ++j;
        if (j == count)
            groups[count++] = w;
        else
            groups[j].stackCount += w.stackCount;
    }
    const int cols = std::max(1, (int)(width / (slot + 8)));
    for (int i = 0; i < count; i++) {
        const float px = x + (i % cols) * (slot + 8), py = y + (i / cols) * (slot + 8);
        const auto& w = groups[i];
        c.rect(px, py, slot, slot, IM_COL32(16, 28, 43, 255), w.isUltimate ? Violet : IM_COL32(90, 111, 136, 255));
        c.image(GetWeaponIcon(w.defId), px + 4, py + 4, slot - 8, slot - 8);
        if (w.stackCount > 1)
            c.text(px + slot - 17, py + slot - 15, 11, Paper, TextFormat("x%d", w.stackCount));
        if (w.isUltimate)
            c.text(px + 3, py - 7, 11, Violet, "U");
    }
}

namespace UiTheme {
ScreenTransition::ScreenTransition(const char* screen) {
    struct Entry {
        int frame = -2;
        float elapsed = 0.f;
    };
    static std::unordered_map<std::string, Entry> entries;
    auto& entry = entries[screen];
    const int frame = ImGui::GetFrameCount();
    if (entry.frame != frame - 1)
        entry.elapsed = 0.f;
    entry.frame = frame;
    entry.elapsed += ImGui::GetIO().DeltaTime;
    progress_ = std::min(1.f, entry.elapsed / .18f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (.35f + .65f * progress_));
    ImGui::BeginDisabled(progress_ < .55f);
}
ScreenTransition::~ScreenTransition() {
    ImGui::EndDisabled();
    ImGui::PopStyleVar();
    if (progress_ < 1.f) {
        const auto size = ImGui::GetIO().DisplaySize;
        ImGui::GetForegroundDrawList()->AddRectFilled({0, 0}, size,
                                                      IM_COL32(4, 10, 18, static_cast<int>(100.f * (1.f - progress_))));
    }
}
} // namespace UiTheme

#include "render/ui_layout.hpp"
#include <raylib.h>
#include <algorithm>

namespace {
ImGuiStyle gBaseStyle;
bool gHasBaseStyle = false;
} // namespace

void SetupImGuiTheme() {
    ImGuiStyle& style = ImGui::GetStyle();

    // Geometry — soft rounding + roomy spacing shared by every window.
    style.WindowRounding = 0.f;
    style.ChildRounding = 0.f;
    style.FrameRounding = 0.f;
    style.GrabRounding = 0.f;
    style.WindowPadding = {16.f, 14.f};
    style.FramePadding = {9.f, 6.f};
    style.ItemSpacing = {9.f, 7.f};
    style.FrameBorderSize = 1.f;
    style.WindowBorderSize = 2.f;

    ImVec4* c = style.Colors;

    // Base surfaces.
    c[ImGuiCol_WindowBg] = {0.09f, 0.14f, 0.20f, 0.98f};
    c[ImGuiCol_PopupBg] = {0.094f, 0.145f, 0.208f, 1.f};
    c[ImGuiCol_ModalWindowDimBg] = {0.01f, 0.025f, 0.05f, 0.72f};
    c[ImGuiCol_TitleBg] = {0.06f, 0.10f, 0.16f, 1.f};
    c[ImGuiCol_TitleBgActive] = {0.094f, 0.145f, 0.208f, 1.f};
    c[ImGuiCol_ChildBg] = {0.055f, 0.085f, 0.12f, 0.88f};
    c[ImGuiCol_Border] = {0.39f, 0.48f, 0.58f, 1.f};
    c[ImGuiCol_Text] = {0.945f, 0.929f, 0.886f, 1.f};
    c[ImGuiCol_TextDisabled] = {0.53f, 0.63f, 0.70f, 1.f};
    c[ImGuiCol_Separator] = {0.25f, 0.34f, 0.42f, 0.80f};

    // Native modal widgets share the approved desktop palette.
    c[ImGuiCol_Button] = {0.08f, 0.13f, 0.19f, 1.f};
    c[ImGuiCol_ButtonHovered] = {0.15f, 0.22f, 0.29f, 1.f};
    c[ImGuiCol_ButtonActive] = {0.11f, 0.17f, 0.23f, 1.f};

    // Frames (sliders, table headers) tinted toward the same teal family.
    c[ImGuiCol_FrameBg] = {0.09f, 0.14f, 0.19f, 1.f};
    c[ImGuiCol_FrameBgHovered] = {0.12f, 0.25f, 0.31f, 1.f};
    c[ImGuiCol_FrameBgActive] = {0.15f, 0.34f, 0.40f, 1.f};
    c[ImGuiCol_Header] = {0.10f, 0.25f, 0.32f, 1.f};
    c[ImGuiCol_HeaderHovered] = {0.14f, 0.37f, 0.45f, 1.f};
    c[ImGuiCol_HeaderActive] = {0.18f, 0.49f, 0.57f, 1.f};
    c[ImGuiCol_SliderGrab] = {0.50f, 0.88f, 0.78f, 1.f};
    c[ImGuiCol_SliderGrabActive] = {1.f, 0.77f, 0.47f, 1.f};
    c[ImGuiCol_NavCursor] = {1.f, 0.77f, 0.47f, 1.f};
    c[ImGuiCol_TableHeaderBg] = {0.07f, 0.13f, 0.18f, 1.f};
    c[ImGuiCol_TableRowBgAlt] = {1.f, 1.f, 1.f, 0.03f};

    gBaseStyle = style;
    gHasBaseStyle = true;
}

void UpdateImGuiLayout() {
    if (!gHasBaseStyle)
        return;
    ImGuiStyle& style = ImGui::GetStyle();
    style = gBaseStyle;
    const UiLayout layout = UiLayout::FromClientSize(GetScreenWidth(), GetScreenHeight());
    if (layout.scale <= 0.f) {
        ImGui::GetIO().FontGlobalScale = 1.f;
        return;
    }
    style.ScaleAllSizes(layout.scale);
    // ScaleAllSizes truncates: below scale 1 a 1 px separator would become 0 and ImGui asserts (the F9 panel draws separators).
    style.SeparatorSize = std::max(1.f, style.SeparatorSize);
    // Font and widget geometry use the same logical-canvas scale.
    ImGui::GetIO().FontGlobalScale = layout.scale;
}

