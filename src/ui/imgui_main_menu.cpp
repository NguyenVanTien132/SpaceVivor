#include "ui/imgui_main_menu.hpp"
#include "../app/main_reset.hpp"
#include "ui/imgui_credits.hpp"
#include "ui/game_state.hpp"
#include "ui/imgui_theme.hpp"
#include "ui/imgui_settings.hpp"
#include "ui/imgui_tech_tree.hpp"
#include "ui/imgui_weapons_arsenal.hpp"
#include "render/ui_layout.hpp"
#include "render/sprite_renderer.hpp"
#include "progression/local_cache.hpp"
#include "components/meta_progression.hpp"
#include "data/data_registry.hpp"
#include "render/ui_textures.hpp"
#include "ui/presentation_labels.hpp"
#include "systems/player_ability_system.hpp"
#include "systems/upgrade_bonuses.hpp"

#include "imgui.h"
#include "rlImGui.h"
#include <raylib.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

ImGuiMainMenu gImGuiMainMenu;

namespace {
constexpr int kShipCount = static_cast<int>(kPlayerShipDefinitions.size());

int ShipIndex(PlayerShipId id) {
    for (int i = 0; i < static_cast<int>(kPlayerShipDefinitions.size()); ++i) {
        if (kPlayerShipDefinitions[static_cast<std::size_t>(i)].id == id)
            return i;
    }
    return 0;
}
} // namespace

void ImGuiMainMenu::show() {
    if (open_)
        return;
    if (world_)
        selectedShip_ = GetSelectedPlayerShip(*world_);
    appearT_ = 0.f;
    open_ = true;
}

void ImGuiMainMenu::hide() {
    if (!open_)
        return;
    open_ = false;
}

void ImGuiMainMenu::updatePlayerInfo(const std::string& username) {
    username_ = username;
}

void ImGuiMainMenu::draw() {
    if (!open_ || gImGuiSettings.isOpen() || gImGuiTechTree.isOpen() || gImGuiWeaponsArsenal.isOpen() ||
        gImGuiCredits.isOpen())
        return;
    UiTheme::ScreenTransition transition("main_menu");
    appearT_ += GetFrameTime();
    int index = ShipIndex(selectedShip_);
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false))
        index = (index + kShipCount - 1) % kShipCount;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false))
        index = (index + 1) % kShipCount;
    selectedShip_ = kPlayerShipDefinitions[index].id;
    if (world_)
        SetSelectedPlayerShip(*world_, selectedShip_);
    int wallet = 0;
    if (world_)
        world_->query_builder<const MetaProgressionData>().with<PlayerTag>().build().each(
            [&](const MetaProgressionData& m) { wallet = m.ec; });
    enum class Action { None, Play, Upgrades, Arsenal, Settings, Credits, Quit };
    Action action = Action::None;
    {
        UiTheme::Canvas c("##main_menu", .24f);
        using namespace UiTheme;
        c.rect(0, 0, 390, 720, IM_COL32(10, 16, 26, 185));
        c.text(58, 48, 80, Paper, "SPACE", 0, true);
        c.text(58, 116, 80, Paper, "VIVOR", 0, true);
        c.text(58, 218, 13, Muted, "SOLO SURVIVAL");
        if (c.button("##launch", "Launch", 58, 286, 295, 60, true, false, true, 26))
            action = Action::Play;
        ImGui::SetItemDefaultFocus();
        c.text(270, 308, 12, IM_COL32(16, 23, 34, 255), "Enter");
        if (c.button("##upgrades", "Upgrades", 58, 364, 295, 48))
            action = Action::Upgrades;
        if (c.button("##arsenal", "Arsenal", 58, 422, 295, 48))
            action = Action::Arsenal;
        if (c.button("##settings", "Settings", 58, 480, 295, 48))
            action = Action::Settings;
        if (c.button("##credits", "Credits", 58, 538, 295, 48))
            action = Action::Credits;
        c.text(263, 381, 12, Muted, "Ship systems");
        c.text(289, 439, 12, Muted, "Weapons");
        c.rect(1095, 31, 142, 46, IM_COL32(17, 28, 41, 255), IM_COL32(82, 100, 121, 255));
        c.text(1112, 40, 23, Amber, TextFormat("%d", wallet), 0, true);
        c.text(1205, 45, 12, Muted, "EC");
        const auto& ship = kPlayerShipDefinitions[index];
        const char* traits[] = {"rapid fire", "piercing", "explosives"};
        // Ability names come from the ship table so the label cannot go stale again.
        std::string roles[kShipCount];
        for (int i = 0; i < kShipCount; ++i)
            roles[i] = std::string(kPlayerShipDefinitions[i].abilityName) + " / " + traits[i];
        const char* summaries[] = {"Make room. Hold your ground.", "Cut a line through the swarm.",
                                   "Silence the swarm, then break it."};
        static_assert(static_cast<int>(std::size(traits)) == kShipCount &&
                          static_cast<int>(std::size(summaries)) == kShipCount,
                      "the menu needs one trait and one summary per ship");
        c.text(490, 91, 13, Amber, roles[index].c_str());
        c.text(490, 120, 42, Paper, ship.name, 0, true);
        c.text(490, 183, 16, Muted, summaries[index]);
        const float a = -.20f;
        auto shipImage = [&](PlayerShipId id, float x, float y, float size, float rotation = 0.f) {
            const auto texture = GetPlayerShipPreviewTexture(id);
            const auto source = ResolveSpriteQuad(texture, 1.f).src;  // current animation frame, so engine flames move
            const float longest = std::max(source.width, source.height);
            if (longest <= 0)
                return;
            const float w = size * source.width / longest, h = size * source.height / longest;
            c.image(texture, x + (size - w) * .5f, y + (size - h) * .5f, w, h, rotation, source);
        };
        shipImage(selectedShip_, 557.5f, 253.5f, 255, a * RAD2DEG);
        c.line(1002, 230, 1002, 426, IM_COL32(105, 125, 146, 255));
        c.image(GetWeaponIcon(ship.starterWeaponDefId), 1024, 241, 40, 40);
        c.text(1078, 236, 13, Muted, "Starting weapon");
        const auto name = WeaponDisplayName(gDataRegistry.getWeapon(ship.starterWeaponDefId).name);
        c.text(1078, 260, 17, Paper, name.c_str());
        const float sx = 1040, sy = 330;
        if (index == 1) {
            for (int i = 0; i < 4; i++)
                c.line(sx - 12 + i * 7, sy - 13 + i * 3, sx - 12 + i * 7, sy + 13 - i * 3, Mint, 1.6f);
        } else {
            if (index == 0)
                c.draw->AddCircle(c.point(sx, sy), 9 * c.layout.scale, Mint, 24, 1.5f * c.layout.scale);
            else
                c.draw->AddNgon(c.point(sx, sy), 11 * c.layout.scale, Mint, 8, 1.5f * c.layout.scale);
            for (int i = 0; i < 4; i++) {
                const float angle = i * PI / 2;
                c.line(sx + std::cos(angle) * 12, sy + std::sin(angle) * 12, sx + std::cos(angle) * 17,
                       sy + std::sin(angle) * 17, Mint, 1.5f);
            }
        }
        c.text(1078, 306, 13, Muted, TextFormat("%.0fs cooldown", ShipAbilityCooldown(ship.id)));
        c.text(1078, 330, 17, Paper, ship.abilityName);
        c.text(1025, 381, 14, Muted, ship.abilityDescription, 205);
        char passiveDesc[96];
        FormatShipPassiveDesc(ship.id, passiveDesc, sizeof(passiveDesc));
        c.text(1025, 440, 13, Muted, "Passive");
        c.text(1025, 460, 17, Paper, ship.passiveName);
        c.text(1025, 486, 14, Muted, passiveDesc, 205);
        c.text(500, 550, 12, Mint, "Flight systems ready");
        for (int i = 0; i < kShipCount; i++) {
            const auto& choice = kPlayerShipDefinitions[i];
            const float x = static_cast<float>(459 + i * 259);
            if (c.button(TextFormat("##ship%d", i), "", x, 571, 259, 76, false, i == index)) {
                selectedShip_ = choice.id;
                if (world_)
                    SetSelectedPlayerShip(*world_, selectedShip_);
            }
            shipImage(choice.id, x + 17, 590, 39);
            c.text(x + 68, 590, 16, Paper, choice.name);
            c.text(x + 68, 616, 12, Muted, roles[i].c_str());
        }
        if (c.button("##controls", "Flight controls", 58, 659, 170, 40, false, false, true, 14))
            ImGui::OpenPopup("Flight controls");
        c.text(894, 674, 13, Muted, "Left / Right   Select ship");
        if (c.button("##quit", "Quit", 1149, 663, 88, 36, false, false, true, 14))
            action = Action::Quit;
        auto center = c.point(640, 360);
        ImGui::SetNextWindowPos(center, ImGuiCond_Always, {.5f, .5f});
        ImGui::SetNextWindowSize({520 * c.layout.scale, 0}, ImGuiCond_Always);
        if (ImGui::BeginPopupModal("Flight controls", nullptr,
                                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped(
                "WASD / Arrows: Move\nSpace: Dash\nE: Ship ability\nEsc: Pause\n\nWeapons fire automatically.");
            if (ImGui::Button("Close", {-FLT_MIN, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            action = Action::None;
        }
        if (gLocalCache.isSaveBlocked())
            c.text(58, 632, 13, Coral, "Profile damaged. Progress cannot be saved.");
    }
    switch (action) {
    case Action::Play:
        hide();
        if (world_)
            ResetGameForNewRun(*world_);
        gGameState.setState(GameState::InGame);
        break;
    case Action::Upgrades:
        gImGuiTechTree.show();
        break;
    case Action::Arsenal:
        gImGuiWeaponsArsenal.show();
        break;
    case Action::Settings:
        gImGuiSettings.show();
        break;
    case Action::Credits:
        gImGuiCredits.show();
        break;
    case Action::Quit:
        quitRequested_ = true;
        hide();
        break;
    default:
        break;
    }
}
