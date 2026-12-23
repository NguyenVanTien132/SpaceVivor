#include "ui/imgui_result_screen.hpp"
#include "ui/imgui_theme.hpp"
#include "ui/imgui_tech_tree.hpp"
#include "components/player_ship.hpp"
#include "render/ui_textures.hpp"
#include "components/gameplay.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "data/data_registry.hpp"
#include "systems/audio_system.hpp"
#include "input/input_manager.hpp"
#include "render/camera_state.hpp"
#include "render/ui_layout.hpp"

#include "imgui.h"
#include <raylib.h>
#include <cinttypes>
#include <cmath>
#include <cstdio>

ImGuiResultScreen gImGuiResultScreen;

namespace {
std::string formatDamage(double d) {
    char buf[24];
    if (d >= 1000000.0)
        snprintf(buf, sizeof(buf), "%.1fM", d / 1000000.0);
    else if (d >= 1000.0)
        snprintf(buf, sizeof(buf), "%.1fK", d / 1000.0);
    else
        snprintf(buf, sizeof(buf), "%.0f", d);
    return buf;
}
} // namespace

void ImGuiResultScreen::setFlag(bool restart, bool mainMenu) {
    if (!world_)
        return;
    world_->query_builder<ResultScreenState>().with<PlayerTag>().build().each(
        [restart, mainMenu](ResultScreenState& rs) {
            rs.active = false;
            if (restart)
                rs.restartRequested = true;
            if (mainMenu)
                rs.mainMenuRequested = true;
        });
}

void ImGuiResultScreen::update() {
    if (!world_)
        return;

    bool shouldShow = false;
    world_->query_builder<const ResultScreenState>().with<PlayerTag>().build().each(
        [&](const ResultScreenState& rs) { shouldShow = rs.active; });

    if (shouldShow && !visible_) {
        visible_ = true;
        showTimer_ = 0.f;
        countT_ = 0.f;
        pendingJuice_ = true;
    } else if (!shouldShow && visible_) {
        visible_ = false;
    }

    if (!visible_)
        return;

    showTimer_ += GetFrameTime();
    countT_ += GetFrameTime();

    // Collect snapshot once per frame (inside the query lambda below).
    struct SnapCache {
        int kills = 0;
        int bossKills = 0;
        int gems = 0;
        int energyCrystals = 0;
        float survivalTime = 0.f;
        int threatLevel = 0;
        int upgrades = 0;
        int dashes = 0;
        double bulletDamage = 0.0;
        double totalDamage = 0.0;
        int earnedEC = 0;
    } snap;

    world_->query_builder<const ResultSnapshot>().with<PlayerTag>().build().each([&](const ResultSnapshot& s) {
        snap.kills = s.kills;
        snap.bossKills = s.bossKills;
        snap.gems = s.gems;
        snap.energyCrystals = s.energyCrystals;
        snap.survivalTime = s.survivalTime;
        snap.threatLevel = s.threatLevel;
        snap.upgrades = s.upgrades;
        snap.dashes = s.dashes;
        snap.bulletDamage = s.bulletDamage;
        snap.totalDamage = s.totalDamage;
        snap.earnedEC = s.earnedEC;
    });

    // One-shot juice on appear: shake + sound.
    if (pendingJuice_) {
        pendingJuice_ = false;
        const auto& vfxCfg = gDataRegistry.getVFX();
        gScreenShake.trigger(vfxCfg.levelUpShakeMag, vfxCfg.levelUpShakeDur);
        EmitAudioEvent(SoundID::kUiClick, 1.f, gCameraState.camera.target.x, gCameraState.camera.target.y, 0);
    }

    // Count-up: ease-out over 0.6 s. Scales all numeric stats from 0 to final.
    constexpr float kCountDur = 0.6f;
    float ct = countT_ / kCountDur;
    ct = ct < 0.f ? 0.f : (ct > 1.f ? 1.f : ct);
    const float countFrac = 1.f - (1.f - ct) * (1.f - ct) * (1.f - ct); // ease-out cubic
    auto scaleI = [countFrac](int v) {
        return (int)(v * countFrac);
    };
    auto scaleD = [countFrac](double v) {
        return v * countFrac;
    };

    enum class Action { None, Restart, MainMenu, Upgrades };
    Action action = Action::None;
    PlayerWeapons weapons{};
    PlayerShipSelection selection{};
    world_->query_builder<const PlayerWeapons, const PlayerShipSelection>().with<PlayerTag>().build().each(
        [&](const PlayerWeapons& w, const PlayerShipSelection& p) {
            weapons = w;
            selection = p;
        });
    {
        UiTheme::Canvas c("##result_solo", .60f);
        using namespace UiTheme;
        c.text(72, 245, 14, Muted, "Run complete");
        c.text(72, 302, 59, Paper, "Ship destroyed.", 440, true);
        c.text(72, 403, 16, Muted, "Use recovered EC to prepare your next flight.", 390);
        const int sec = (int)snap.survivalTime;
        c.text(72, 458, 34, Paper, TextFormat("%02d:%02d", sec / 60, sec % 60), 0, true);
        c.text(72, 511, 14, Muted, GetPlayerShipDefinition(selection.id).name);
        c.rect(586, 84, 622, 552, IM_COL32(24, 37, 53, 255), IM_COL32(100, 123, 147, 255));
        c.rect(586, 84, 622, 3, Amber);
        c.text(617, 118, 26, Paper, "Recovered from deep space", 0, true);
        const char* labels[] = {"Enemies destroyed", "Threat level", "Damage dealt", "Upgrade cards"};
        std::string values[4] = {std::to_string(scaleI(snap.kills)), std::to_string(scaleI(snap.threatLevel)),
                                 formatDamage(scaleD(snap.totalDamage)), std::to_string(scaleI(snap.upgrades))};
        for (int i = 0; i < 4; i++) {
            float x = static_cast<float>(617 + (i % 2) * 293), y = static_cast<float>(173 + (i / 2) * 82);
            c.text(x, y, 30, Paper, values[i].c_str(), 0, true);
            c.text(x, y + 43, 13, Muted, labels[i]);
        }
        Inventory(c, weapons, 617, 334, 560, 40);
        c.line(617, 428, 1177, 428, IM_COL32(80, 96, 115, 255));
        c.text(617, 449, 16, Paper, "Energy Crystals");
        c.text(617, 475, 13, Muted, "Recovered this flight");
        c.text(1046, 444, 28, Amber, TextFormat("+%d EC", scaleI(snap.earnedEC)), 0, true);
        const bool enabled = showTimer_ > .5f;
        if (c.button("##upgrades", "Ship upgrades", 617, 508, 560, 52, true, false, enabled, 17))
            action = Action::Upgrades;
        if (c.button("##hangar", "Back to hangar  [M]", 617, 571, 343, 42, false, false, enabled, 15))
            action = Action::MainMenu;
        if (c.button("##restart", "Restart  [R]", 973, 571, 204, 42, false, false, enabled, 15))
            action = Action::Restart;
        if (enabled) {
            if (gInputManager.isActionPressed(VirtualAction::Restart))
                action = Action::Restart;
            if (gInputManager.isActionPressed(VirtualAction::MainMenu) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                action = Action::MainMenu;
        }
    }
    switch (action) {
    case Action::Restart:
        setFlag(true, false);
        break;
    case Action::MainMenu:
        setFlag(false, true);
        break;
    case Action::Upgrades:
        setFlag(false, true);
        gImGuiTechTree.show();
        break;
    default:
        break;
    }
}
