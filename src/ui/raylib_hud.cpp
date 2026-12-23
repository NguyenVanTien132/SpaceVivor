#include "ui/raylib_hud.hpp"
#include "ui/game_state.hpp"
#include "ui/imgui_pause_menu.hpp"
#include "imgui.h"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/player_ship.hpp"
#include "components/upgrades.hpp"
#include "components/tags.hpp"
#include "data/data_registry.hpp"
#include "progression/tech_tree.hpp"
#include "render/ui_textures.hpp"
#include "render/display_canvas.hpp"
#include "render/sprite_renderer.hpp"
#include <rlgl.h>
#include "render/render_helpers.hpp"
#include "render/visual_style.hpp"
#include "systems/ability_effects.hpp"
#include "systems/player_ability_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include <algorithm>
#include <cmath>
#include <array>
#include <string>

#include <memory>

RaylibHud gRaylibHud;
namespace {
float xpDisplay = -1.f;
std::array<float, 2> previousCooldown{}, readyFlash{};
using HudPlayerQuery = flecs::query<const GameStats, const PlayerWeapons, const PlayerUpgrades, const UpgradeHUDState,
                                    const PlayerShipSelection, const PlayerAbilityState, const HPComponent,
                                    const DashState>;
std::unique_ptr<HudPlayerQuery> s_hudPlayerQuery;
} // namespace
void RaylibHud::setWorld(flecs::world* world) {
    s_hudPlayerQuery.reset();
    world_ = world;
    if (world_) {
        s_hudPlayerQuery = std::make_unique<HudPlayerQuery>(
            world_
                ->query_builder<const GameStats, const PlayerWeapons, const PlayerUpgrades, const UpgradeHUDState,
                                const PlayerShipSelection, const PlayerAbilityState, const HPComponent,
                                const DashState>()
                .with<PlayerTag>()
                .with<ActiveTag>()
                .build());
    }
}
void ResetRaylibHudState() {
    xpDisplay = -1.f;
    previousCooldown = {};
    readyFlash = {};
}
namespace {
// The HUD is drawn on its own 960x540 pixel grid (1 unit = 1 texel) and magnified with nearest sampling.
constexpr int kGridW = DisplayCanvas::kPixelGridWidth, kGridH = DisplayCanvas::kPixelGridHeight;
RenderTexture2D s_hudUi{};

Texture2D Glyph(const char* name) {
    return GetPixelVfx(TextFormat("vfx_glyph_%s", name));
}
} // namespace

void UnloadRaylibHud() {
    if (s_hudUi.id)
        UnloadRenderTexture(s_hudUi);
    s_hudUi = {};
}

void RaylibHud::update() {
    if (!world_ || gGameState.getState() != GameState::InGame)
        return;
    const auto canvas = DisplayCanvas::FromClientSize(GetScreenWidth(), GetScreenHeight());
    if (!canvas.isDrawable() || !s_hudPlayerQuery)
        return;
    if (!s_hudUi.id) {
        s_hudUi = LoadRenderTexture(kGridW, kGridH);
        SetTextureFilter(s_hudUi.texture, TEXTURE_FILTER_POINT);
    }
    const float scale = canvas.viewport.width / kGridW;

    BeginTextureMode(s_hudUi);
    ClearBackground(BLANK);
    // Alpha accumulates like normal blending (see render_system) and is composited premultiplied below.
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD,
                              RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    auto rect = [](float x, float y, float w, float h, Color fill, Color edge = BLANK) {
        DrawRectangleRec({x, y, w, h}, fill);
        if (edge.a)
            DrawRectangleLinesEx({x, y, w, h}, 1, edge);
    };
    auto panel = [&](float x, float y, float w, float h, Color edge = {58, 75, 93, 255}) {
        rect(x, y, w, h, {11, 20, 34, 215}, edge);
    };
    auto txt = [](float x, float y, int px, Color c, const char* text) {
        DrawTextEx(visual::PixelFont(px), text, {std::round(x), std::round(y)}, static_cast<float>(px), 0.f, c);
    };
    auto textWidth = [](int px, const char* text) {
        return MeasureTextEx(visual::PixelFont(px), text, static_cast<float>(px), 0.f).x;
    };
    auto sprite = [](Texture2D t, float x, float y) {
        if (t.id)
            DrawTexture(t, static_cast<int>(x), static_cast<int>(y), WHITE);
    };
    bool pausePressed = false;
    Rectangle pauseRect{};

    s_hudPlayerQuery->each([&](const GameStats& stats, const PlayerWeapons& pw, const PlayerUpgrades& pu, const UpgradeHUDState& hud,
                  const PlayerShipSelection& selection, const PlayerAbilityState& ability, const HPComponent& hp,
                  const DashState& dash) {
            const bool alive = hp.current > 0, choosing = hud.active && alive;
            const auto& ship = GetPlayerShipDefinition(selection.id);
            const auto& pd = gDataRegistry.getPlayer();
            float prev = 0;
            if (hud.upgradeStep > 0)
                prev = hud.nextThresholdXP -
                       calcUpgradeThresholdPower(hud.upgradeStep, pd.levelXpBase, pd.levelXpExponent);
            const float span = hud.nextThresholdXP - prev,
                        xp = span > 0 ? std::clamp((stats.xp - prev) / span, 0.f, 1.f) : 0;
            if (xpDisplay < 0 || xp < xpDisplay - .05f)
                xpDisplay = xp;
            else
                xpDisplay += (xp - xpDisplay) * (1 - std::exp(-gDataRegistry.getVFX().xpBarLerpSpeed * GetFrameTime()));
            if (IsTimeFrozen(*world_))
                rect(0, 0, kGridW, kGridH, {60, 120, 200, 34}); // Time Freeze tint
            if (OverclockHaste(*world_) > 1.f) {                // Overclock: lit screen edges
                const Color glow{35, 205, 255, 110};
                rect(0, 0, kGridW, 3, glow);
                rect(0, kGridH - 3, kGridW, 3, glow);
                rect(0, 0, 3, kGridH, glow);
                rect(kGridW - 3, 0, 3, kGridH, glow);
            }
            rect(0, 0, kGridW, 4, {36, 43, 57, 255});
            rect(0, 0, std::round(kGridW * xpDisplay), 4, {186, 172, 255, 255});

            const float health = hp.max > 0 ? std::clamp(hp.current / hp.max, 0.f, 1.f) : 0;
            const Color tone = health <= .2f ? Color{255, 130, 123, 255} : Color{128, 224, 198, 255};
            panel(12, 12, 124, 46);
            rect(12, 12, 2, 46, tone);
            txt(22, 15, 10, visual::Muted, ship.name);
            const char* level = TextFormat("Lv.%d", hud.upgradeStep + 1);
            txt(126 - textWidth(10, level), 15, 10, visual::Paper, level);
            for (int i = 0; i < 12; i++)
                rect(22 + i * 9.f, 29, 7, 5, i < health * 12 ? tone : Color{45, 56, 72, 255});
            txt(22, 38, 14, visual::Paper, TextFormat("%.0f/%.0f", std::max(0.f, hp.current), hp.max));

            const int sec = (int)stats.survivalTime;
            const char* clock = TextFormat("%02d:%02d", sec / 60, sec % 60);
            panel(432, 10, 96, 26);
            txt(480 - textWidth(16, clock) * .5f, 14, 16, visual::Paper, clock);
            const float uiDt = choosing ? 0.f : GetFrameTime();

            // Real-time in-match earned EC calculation matching combat_system.cpp
            const auto& ecFormula = gDataRegistry.getECFormula();
            const float tMin = stats.survivalTime / 60.f;
            const float rawEarned = ecFormula.M * ecFormula.w * (1.f - std::pow(1.f - ecFormula.r, tMin)) +
                                    ecFormula.M * tMin * (1.f - ecFormula.w) / (tMin + ecFormula.k) +
                                    ecFormula.B * static_cast<float>(stats.bossKills);
            const int baseEarned = std::max(0, static_cast<int>(std::round(rawEarned)));
            const int earnedEC = static_cast<int>(std::round(baseEarned * gTechTreeBonuses.ecBonusMult));
            const std::string kills = TextFormat("%d", stats.killCount);
            const std::string ec = earnedEC > 0 ? TextFormat("%d(+%d)", stats.energyCrystals, earnedEC)
                                                : TextFormat("%d", stats.energyCrystals);
            const float statsWidth = std::max(120.f, textWidth(12, kills.c_str()) + textWidth(12, ec.c_str()) + 66);
            const float statsX = 912 - statsWidth;
            panel(statsX, 10, statsWidth, 22);
            sprite(Glyph("kill"), statsX + 5, 13);
            txt(statsX + 24, 15, 12, visual::Paper, kills.c_str());
            const float ecX = statsX + 28 + textWidth(12, kills.c_str()) + 14;
            sprite(Glyph("ec"), ecX, 13);
            txt(ecX + 19, 15, 12, visual::Orange, ec.c_str());
            pauseRect = {918, 10, 22, 22};
            panel(pauseRect.x, pauseRect.y, pauseRect.width, pauseRect.height, {101, 117, 138, 255});
            sprite(Glyph("pause"), pauseRect.x + 3, pauseRect.y + 3);

            if (!choosing && alive) {
                pausePressed = true; // the hit area is created after the pixel layer is composited
                auto abilityBox = [&](float x, const char* key, const char* glyph, const char* label, float remaining,
                                      float total, bool disabled) {
                    const int index = key[0] == 'S' ? 0 : 1;
                    if (!disabled && previousCooldown[index] > 0 && remaining <= 0)
                        readyFlash[index] = .18f;
                    previousCooldown[index] = disabled ? 0.f : remaining;
                    readyFlash[index] = std::max(0.f, readyFlash[index] - uiDt);
                    const float y = 478;
                    panel(x, y, 48, 50, readyFlash[index] > 0 ? Color{165, 236, 219, 255} : Color{82, 103, 126, 255});
                    txt(x + 4, y + 2, 10, visual::Muted, key);
                    sprite(Glyph(glyph), x + 16, y + 14);
                    const float ratio = disabled ? 0.f : (total > 0 ? std::clamp(remaining / total, 0.f, 1.f) : 0);
                    if (ratio > 0) // cooldown shade drains from the top
                        rect(x + 1, y + 1, 46, std::round(48 * ratio), {4, 11, 21, 170});
                    const char* stateLabel = disabled ? "OFF" : label;
                    txt(x + 24 - textWidth(10, stateLabel) * .5f, y + 37, 10, disabled ? visual::Orange : visual::Muted,
                        stateLabel);
                };
                const float dashCooldown = std::max(.01f, dash.dashCooldown * gUpgradeBonuses.dashCDRMult);
                abilityBox(804, "SPACE", "dash", "DASH", dash.cooldownTimer, dashCooldown, dash.disabled);
                const char* abilityGlyph = selection.id == PlayerShipId::Vanguard ? "overclock"
                                           : selection.id == PlayerShipId::Lancer ? "freeze"
                                                                                  : "suppression";
                if (ability.activeRemaining > 0)
                    abilityBox(858, "E", abilityGlyph, "ACTIVE", ability.activeDuration - ability.activeRemaining,
                               ability.activeDuration, false);
                else
                    abilityBox(858, "E", abilityGlyph, ship.abilityName, ability.cooldownRemaining,
                               ShipAbilityCooldown(ship.id), false);
                std::array<WeaponInstance, kMaxWeaponSlots> groups{};
                int count = 0;
                for (int i = 0; i < pw.count; i++) {
                    const auto& w = pw.slots[i];
                    if (w.defId < 0)
                        continue;
                    int j = 0;
                    while (j < count && groups[j].defId != w.defId)
                        j++;
                    if (j == count)
                        groups[count++] = w;
                    else
                        groups[j].stackCount += w.stackCount;
                }
                // Both rows share one 34 px grid of 32 px panels so weapons and upgrades line up column for column.
                constexpr int columns = 14;
                const int rows = std::max(1, (count + columns - 1) / columns);
                const float top = 528 - rows * 34.f;
                for (int i = 0; i < count; i++) {
                    const float x = 12 + (i % columns) * 34.f, y = top + (i / columns) * 34.f;
                    const auto& w = groups[i];
                    panel(x, y, 32, 32, w.isUltimate ? Color{186, 172, 255, 255} : Color{90, 111, 136, 255});
                    const Texture2D icon = GetWeaponIcon(w.defId);
                    if (icon.id)
                        DrawTexture(icon, static_cast<int>(x + 4), static_cast<int>(y + 4), WHITE);
                    if (w.stackCount > 1)
                        txt(x + 19, y + 20, 10, visual::Paper, TextFormat("x%d", w.stackCount));
                    if (w.isUltimate)
                        txt(x + 2, y - 8, 10, {186, 172, 255, 255}, "U");
                }
                int slot = 0;
                for (int i = 0; i < kUpgradeCount; i++)
                    if (pu.stacks[i]) {
                        const float x = 12 + (slot % columns) * 34.f, y = top - 34.f * (1 + slot / columns);
                        ++slot;
                        panel(x, y, 32, 32, Color{140, 120, 70, 255});
                        const Texture2D icon = GetUpgradeIcon(i);
                        if (icon.id) // the sheet is paused in the HUD: frame 0 only
                            DrawTextureRec(icon, UiIconFrame(icon, -1.0), {std::floor(x + 4), std::floor(y + 4)}, WHITE);
                        if (pu.stacks[i] > 1)
                            txt(x + 19, y + 20, 10, visual::Orange, TextFormat("%d", pu.stacks[i]));
                    }
            }
            if (alive && health <= .2f) {
                panel(12, 66, 170, 20, {255, 130, 123, 255});
                txt(20, 71, 10, {255, 130, 123, 255}, "Low hull - collect health");
            }
        });
    EndBlendMode();
    EndTextureMode();

    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    DrawTexturePro(s_hudUi.texture, {0, 0, static_cast<float>(kGridW), -static_cast<float>(kGridH)}, canvas.viewport,
                   {0, 0}, 0, WHITE);
    EndBlendMode();

    if (pausePressed) {
        ImGui::SetNextWindowPos({canvas.viewport.x + pauseRect.x * scale, canvas.viewport.y + pauseRect.y * scale},
                                ImGuiCond_Always);
        ImGui::SetNextWindowSize({pauseRect.width * scale, pauseRect.height * scale}, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        bool pause = false;
        if (ImGui::Begin("##hud_pause", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoFocusOnAppearing))
            pause = ImGui::InvisibleButton("Pause game", {pauseRect.width * scale, pauseRect.height * scale});
        ImGui::End();
        ImGui::PopStyleVar();
        if (pause) {
            gGameState.setState(GameState::Paused);
            gImGuiPauseMenu.show();
        }
    }
}
