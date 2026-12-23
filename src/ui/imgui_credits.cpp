#include "ui/imgui_credits.hpp"
#include "input/input_manager.hpp"
#include "ui/imgui_theme.hpp"
#include "imgui.h"
#include "render/ui_layout.hpp"
#include <raylib.h>

ImGuiCredits gImGuiCredits;

void ImGuiCredits::show() {
    if (open_)
        return;
    open_ = true;
}

void ImGuiCredits::hide() {
    if (!open_)
        return;
    open_ = false;
}

void ImGuiCredits::draw() {
    if (!open_)
        return;
    UiTheme::ScreenTransition transition("credits");
    bool close = gInputManager.isActionPressed(VirtualAction::Back) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    {
        UiTheme::Canvas c("##credits", .50f);
        using namespace UiTheme;
        c.title("Credits", "SpaceVivor");
        c.text(455, 148, 43, Paper, "SPACEVIVOR", 0, true);
        c.text(506, 207, 15, Muted, "A bullet-heaven survival roguelite");
        const char* labels[] = {"Design & programming", "Built with", "Typography"};
        const char* values[] = {"Nguyen Van Tien\nVu Thanh Nam", "Raylib / Flecs / Dear ImGui", "Pixelify Sans"};
        for (int i = 0; i < 3; i++) {
            const float y = static_cast<float>(267 + i * 55);
            c.text(298, y, 16, Muted, labels[i]);
            c.text(833, y, 16, Paper, values[i], 360);
            c.line(280, y + 41, 1000, y + 41, IM_COL32(77, 96, 117, 255));
        }
        c.text(566, 453, 20, Paper, "Special thanks", 0, true);
        c.text(483, 491, 15, Muted, "The open-source game-dev community\nand everyone who playtested.");
        c.text(480, 557, 13, Muted, "Fonts distributed under the SIL Open Font License.");
        close = c.back() || c.rimClicked() || close;
    }
    if (close)
        hide();
}
