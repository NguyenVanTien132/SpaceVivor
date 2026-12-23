#include "ui/imgui_pause_menu.hpp"

#include "ui/game_state.hpp"
#include "ui/imgui_theme.hpp"
#include "components/gameplay.hpp"
#include "components/combat.hpp"
#include "components/player_ship.hpp"
#include "components/tags.hpp"
#include "ui/imgui_main_menu.hpp"
#include "ui/imgui_settings.hpp"
#include "input/input_manager.hpp"
#include "systems/upgrade_hud_system.hpp"
#include "render/ui_layout.hpp"
#include "../app/main_reset.hpp"

#include "imgui.h"
#include <raylib.h>
#include <cmath>

ImGuiPauseMenu gImGuiPauseMenu;

void ImGuiPauseMenu::show() {
    if (open_)
        return;
    showAbandonConfirm_ = false;
    appearT_ = 0.f;
    openingShortcut_ = true;
    open_ = true;
}

void ImGuiPauseMenu::hide() {
    if (!open_)
        return;
    showAbandonConfirm_ = false;
    open_ = false;
}

void ImGuiPauseMenu::draw() {
    if (!open_ || gImGuiSettings.isOpen())
        return;
    appearT_ += GetFrameTime();
    enum class Action { None, Resume, Settings, AskAbandon, ConfirmAbandon, CancelAbandon };
    Action action = Action::None;
    const bool accept = !openingShortcut_;
    openingShortcut_ = false;
    if (accept &&
        (gInputManager.isActionPressed(VirtualAction::Back) || gInputManager.isActionPressed(VirtualAction::Pause)))
        action = showAbandonConfirm_ ? Action::CancelAbandon : Action::Resume;
    GameStats stats{};
    PlayerWeapons weapons{};
    PlayerShipSelection selection{};
    if (world_)
        world_->query_builder<const GameStats, const PlayerWeapons, const PlayerShipSelection>()
            .with<PlayerTag>()
            .build()
            .each([&](const GameStats& s, const PlayerWeapons& w, const PlayerShipSelection& p) {
                stats = s;
                weapons = w;
                selection = p;
            });
    const auto& ship = GetPlayerShipDefinition(selection.id);
    {
        UiTheme::Canvas c("##pause_menu", .76f);
        using namespace UiTheme;
        c.text(254, 198, 14, Amber, "Flight on hold");
        c.text(254, 232, 60, Paper, "Paused", 0, true);
        if (c.button("##resume", "Resume flight", 254, 319, 350, 59, true, false, true, 24))
            action = Action::Resume;
        ImGui::SetItemDefaultFocus();
        c.text(557, 340, 12, IM_COL32(16, 23, 34, 255), "Esc");
        if (c.button("##settings", "Settings", 254, 391, 350, 55, false, false, true, 21))
            action = Action::Settings;
        if (c.button("##end", "End flight", 254, 458, 350, 55, false, false, true, 21))
            action = Action::AskAbandon;
        c.line(676, 208, 676, 549, IM_COL32(100, 123, 147, 255));
        c.text(707, 210, 13, Muted, "Ship systems");
        c.text(707, 245, 31, Paper, ship.name, 0, true);
        c.text(707, 296, 15, Muted, ship.abilityName);
        const int sec = (int)stats.survivalTime;
        c.text(707, 332, 26, Paper, TextFormat("%02d:%02d", sec / 60, sec % 60), 0, true);
        c.text(707, 390, 15, Muted, "Enemies destroyed");
        c.text(1001, 390, 15, Paper, TextFormat("%d", stats.killCount));
        c.text(707, 427, 15, Muted, "Energy Crystals");
        c.text(1001, 427, 15, Paper, TextFormat("%d", stats.energyCrystals));
        Inventory(c, weapons, 707, 472, 335, 40);
        if (action == Action::AskAbandon) {
            showAbandonConfirm_ = true;
            ImGui::OpenPopup("End this flight?");
            action = Action::None;
        }
        ImGui::SetNextWindowPos(c.point(640, 360), ImGuiCond_Always, {.5f, .5f});
        ImGui::SetNextWindowSize({550 * c.layout.scale, 0}, ImGuiCond_Always);
        if (ImGui::BeginPopupModal("End this flight?", nullptr,
                                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("End this flight and return to the hangar. No EC will be recovered.");
            ImGui::Spacing();
            if (ImGui::Button("Keep flying"))
                action = Action::CancelAbandon;
            ImGui::SameLine();
            if (ImGui::Button("End flight"))
                action = Action::ConfirmAbandon;
            const auto p = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize(), m = ImGui::GetIO().MousePos;
            if (!ImGui::IsWindowAppearing() && ImGui::IsMouseClicked(0) &&
                (m.x < p.x || m.y < p.y || m.x > p.x + sz.x || m.y > p.y + sz.y))
                action = Action::CancelAbandon;
            if (action == Action::CancelAbandon || action == Action::ConfirmAbandon)
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        // A click on another ImGui window (the dev-tool panel) is not a click outside the menu.
        const bool overOtherWindow = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) && !ImGui::IsWindowHovered();
        if (!showAbandonConfirm_ && appearT_ > .15f && ImGui::IsMouseClicked(0) && !ImGui::IsAnyItemActive() &&
            !overOtherWindow) {
            const auto m = ImGui::GetIO().MousePos, a = c.point(240, 180), b = c.point(1060, 570);
            if (m.x < a.x || m.y < a.y || m.x > b.x || m.y > b.y)
                action = Action::Resume;
        }
    }
    switch (action) {
    case Action::Resume:
        hide();
        gGameState.setState(GameState::InGame);
        if (world_)
            ResyncUpgradeHUDFlag(*world_);
        break;
    case Action::Settings:
        gImGuiSettings.show();
        break;
    case Action::ConfirmAbandon:
        hide();
        if (world_)
            ResetGameForNewRun(*world_);
        gGameState.setState(GameState::MainMenu);
        gImGuiMainMenu.show();
        break;
    case Action::CancelAbandon:
        showAbandonConfirm_ = false;
        break;
    default:
        break;
    }
}
