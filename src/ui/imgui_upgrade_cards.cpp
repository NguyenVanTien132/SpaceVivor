#include "ui/imgui_upgrade_cards.hpp"
#include "ui/game_state.hpp"
#include "ui/imgui_theme.hpp"
#include "components/gameplay.hpp"
#include "components/combat.hpp"
#include "components/tags.hpp"
#include "data/data_registry.hpp"
#include "render/ui_textures.hpp"
#include "render/ui_layout.hpp"

#include "imgui.h"
#include "rlImGui.h"
#include <raylib.h>
#include <algorithm>
#include <cstdio>
#include <memory>

ImGuiUpgradeCards gImGuiUpgradeCards;

namespace {
std::unique_ptr<flecs::query<const UpgradeHUDState>> s_upgradeHudConstQuery;
} // namespace

void ImGuiUpgradeCards::setWorld(flecs::world* world) {
    s_upgradeHudConstQuery.reset();
    world_ = world;
    if (world_) {
        s_upgradeHudConstQuery = std::make_unique<flecs::query<const UpgradeHUDState>>(
            world_->query_builder<const UpgradeHUDState>().with<PlayerTag>().with<ActiveTag>().build());
    }
}

void ImGuiUpgradeCards::requestCardClick(int idx) {
    if (!world_ || idx < 0 || idx >= 3)
        return;
    world_->defer_begin();
    world_->query_builder<UpgradeHUDState>().with<PlayerTag>().with<ActiveTag>().build().each(
        [idx](UpgradeHUDState& hud) {
            if (!hud.active)
                return;
            hud.focusIdx = idx;
            hud.clickedCardIdx = idx;
        });
    world_->defer_end();
}

void ImGuiUpgradeCards::update() {
    if (!world_)
        return;
    if (!gGameState.isGameplayActive()) {
        visible_ = false;
        return;
    }

    if (!s_upgradeHudConstQuery)
        return;

    bool wantVisible = false;
    struct State {
        UpgradeHUDCard cards[3] = {};
        int focusIdx = 0;
        float timeoutTimer = 0.f;
        int pendingBatches = 0;
    } s;

    s_upgradeHudConstQuery->each([&](flecs::entity e, const UpgradeHUDState& hud) {
        const auto* hp = e.try_get<HPComponent>();
        wantVisible = hud.active && (!hp || hp->current > 0.f);
        if (wantVisible) {
            for (int i = 0; i < 3; ++i)
                s.cards[i] = hud.cards[i];
            s.focusIdx = hud.focusIdx;
            s.timeoutTimer = hud.timeoutTimer;
            s.pendingBatches = hud.pendingBatches;
        }
    });

    visible_ = wantVisible;
    if (!visible_)
        return;

    const float hudTimeout = gDataRegistry.getPlayer().hudTimeout;
    const float remaining = std::max(0.f, hudTimeout - s.timeoutTimer);
    float frac = (hudTimeout > 0.f) ? (remaining / hudTimeout) : 0.f;
    frac = frac < 0.f ? 0.f : (frac > 1.f ? 1.f : frac);

    int clicked = -1;
    {
        UiTheme::Canvas c("##upgrade_cards", .40f, false);
        using namespace UiTheme;
        c.text(565, 103, 14, Violet, "Flight paused");
        c.text(438, 134, 38, Paper, "Choose an upgrade", 0, true);
        c.text(499, 188, 14, Muted, "Select one to resume your flight.");
        const ImU32 tones[] = {Amber, Violet, Mint};
        for (int i = 0; i < 3; i++) {
            const float x = static_cast<float>(140 + i * 339), y = 228;
            const auto& card = s.cards[i];
            const bool enabled = card.id >= 0;
            if (c.button(TextFormat("##choose%d", i), "", x, y, 322, 348, false, i == s.focusIdx, enabled, 17, true))
                clicked = i;
            c.rect(x + 24, y, 274, 2, tones[i]);
            // The 24 px frames are shown at 3x, and only here do they play (the game is paused while the cards are up).
            { const Texture2D icon = GetUpgradeIcon(card.id); c.image(icon, x + 24, y + 18, 72, 72, 0, UiIconFrame(icon, GetTime())); }
            c.text(x + 24, y + 112, 26, enabled ? Paper : Muted, enabled ? card.name : "Unavailable", 274, true);
            c.text(x + 24, y + 168, 15, Muted, card.desc, 274);
            c.text(x + 24, y + 242, 26, tones[i], TextFormat("x%d  >  x%d", card.stackOwned, card.stackOwned + 1), 0,
                   true);
            c.line(x + 24, y + 279, x + 298, y + 279, IM_COL32(80, 96, 115, 255));
            c.text(x + 24, y + 307, 12, Muted, "Applies to this flight");
            c.text(x + 283, y + 303, 16, Paper, TextFormat("%d", i + 1));
        }
        c.text(374, 601, 13, Muted, "1 / 2 / 3   Choose     Tab   Focus     Enter   Confirm     P   Skip");
        c.text(512, 635, 13, Muted, TextFormat("Auto-select in %.0fs", remaining));
        c.rect(140, 660, 1000, 3, IM_COL32(38, 52, 68, 255));
        c.rect(140, 660, 1000 * frac, 3, Violet);
    }
    if (clicked >= 0)
        requestCardClick(clicked);
}
