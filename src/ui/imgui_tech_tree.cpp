#include "ui/imgui_tech_tree.hpp"
#include "input/input_manager.hpp"
#include "components/meta_progression_codec.hpp"
#include "components/tags.hpp"
#include "progression/progression_manager.hpp"
#include "progression/progression_service.hpp"
#include "render/ui_textures.hpp"
#include "render/ui_layout.hpp"

#include "ui/imgui_theme.hpp"
#include "imgui.h"
#include "rlImGui.h"
#include <raylib.h>
#include <algorithm>
#include <cstdio>
#include <iterator>

ImGuiTechTree gImGuiTechTree;

void ImGuiTechTree::snapshotMeta() {
    hasMeta_ = false;
    if (!world_)
        return;
    world_->query_builder<const MetaProgressionData>().with<PlayerTag>().build().each(
        [&](const MetaProgressionData& m) {
            cachedMeta_ = m;
            hasMeta_ = true;
        });
}

void ImGuiTechTree::mapError(const std::string& err) {
    purchaseError_ = err;
}

void ImGuiTechTree::show() {
    if (open_)
        return;
    purchaseError_.clear();
    snapshotMeta();
    open_ = true;
}

void ImGuiTechTree::hide() {
    if (!open_)
        return;
    open_ = false;
}

void ImGuiTechTree::onBuyClick(int i) {
    if (!hasMeta_)
        return;
    if (i < 0 || i >= PlayerTechTree::kCount)
        return;
    const auto& def = kBranchDefs[i];
    const auto branch = static_cast<TechBranch>(i);
    if (cachedMeta_.ec < def.costPerLevel)
        return;
    if (cachedMeta_.tree.getLevel(branch) >= def.maxLevel)
        return;

    purchaseError_.clear();

    const char* contractKey = MetaProgressionBranchKey(i);
    if (!contractKey) {
        purchaseError_ = "Invalid branch.";
        return;
    }
    const UpgradeMutationResult result = gProgression.purchaseUpgrade(contractKey, 1);
    if (result.ok) {
        if (world_)
            gProgressionService.applyUpgradePurchaseToWorld(*world_, i, result.newLevel, result.ecTotal);
        snapshotMeta();
    } else {
        mapError(ProgressionErrorMessage(result.error));
    }
}

void ImGuiTechTree::onRespecClick() {
    if (!hasMeta_)
        return;
    const int totalSpent = cachedMeta_.tree.totalECSpent();
    if (totalSpent == 0)
        return;

    purchaseError_.clear();

    const UpgradeMutationResult result = gProgression.respec();
    if (result.ok) {
        if (world_)
            gProgressionService.applyRespecToWorld(*world_, result.ecTotal);
        snapshotMeta();
    } else {
        purchaseError_ = ProgressionErrorMessage(result.error);
    }
}

void ImGuiTechTree::draw() {
    if (!open_)
        return;
    UiTheme::ScreenTransition transition("tech_tree");
    bool close = gInputManager.isActionPressed(VirtualAction::Back) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    {
        UiTheme::Canvas c("##tech_tree", .50f);
        using namespace UiTheme;
        const auto vm = gProgressionService.buildTechTreeViewModel(hasMeta_ ? cachedMeta_ : MetaProgressionData{});
        c.title("Ship upgrades", "Upgrade every flight. Each installed level stays with you.", vm.ec);
        int total = 0;
        for (int i = 0; i < PlayerTechTree::kCount; i++)
            total += vm.rows[i].level;
        c.text(904, 49, 13, Muted, TextFormat("%d levels installed", total));
        const int ids[] = {0, 1, 6, 7, 4, 5, 2, 3};
        const float ys[] = {140, 140, 221, 221, 339, 339, 457, 457};
        static_assert(static_cast<int>(std::size(ids)) == PlayerTechTree::kCount &&
                          static_cast<int>(std::size(ys)) == PlayerTechTree::kCount,
                      "the tech tree screen needs one layout slot per branch");
        const char* groups[] = {"Firepower", "Survival", "Recovery"};
        const float gy[] = {114, 313, 431};
        c.line(56, 120, 56, 548, IM_COL32(99, 121, 144, 255));
        for (int i = 0; i < 3; i++) {
            c.rect(52, gy[i] + 4, 8, 8, IM_COL32(14, 24, 39, 255), Amber);
            c.text(79, gy[i], 15, Muted, groups[i]);
        }
        for (int j = 0; j < PlayerTechTree::kCount; j++) {
            const int i = ids[j];
            const auto& b = kBranchDefs[i];
            const float x = (j % 2) != 0 ? 417.f : 79.f, y = ys[j];
            if (c.button(TextFormat("##branch%d", i), "", x, y, 330, 72, false, i == selectedBranch_, hasMeta_))
                selectedBranch_ = i;
            { const Texture2D icon = GetBranchIcon(i); c.image(icon, x + 14, y + 18, 34, 34, 0, UiIconFrame(icon, GetTime())); }
            c.text(x + 56, y + 14, 15, Paper, b.name);
            c.text(x + 56, y + 41, 12, Muted, TextFormat("+%.0f%% installed", vm.rows[i].level * b.bonusPerLevel));
            c.text(x + 295, y + 12, 20, Muted, TextFormat("%d", vm.rows[i].level), 0, true);
            c.text(x + 295, y + 44, 12, Muted, TextFormat("/ %d", b.maxLevel));
        }
        const auto& def = kBranchDefs[selectedBranch_];
        const auto& row = vm.rows[selectedBranch_];
        c.rect(783, 112, 455, 490, IM_COL32(24, 37, 53, 255), IM_COL32(100, 123, 147, 255));
        c.rect(783, 112, 455, 3, Amber);
        c.rect(811, 140, 64, 64, IM_COL32(16, 26, 41, 255), IM_COL32(86, 107, 131, 255));
        { const Texture2D icon = GetBranchIcon(selectedBranch_); c.image(icon, 821, 150, 44, 44, 0, UiIconFrame(icon, GetTime())); }
        c.text(811, 226, 29, Paper, def.name, 390, true);
        c.text(811, 272, 15, Muted, def.description, 390);
        c.text(811, 334, 38, Paper, TextFormat("+%.0f%%", row.level * def.bonusPerLevel), 0, true);
        c.text(998, 350, 26, Muted, ">");
        c.text(1126, 334, 38, Amber, TextFormat("+%.0f%%", std::min(row.level + 1, def.maxLevel) * def.bonusPerLevel),
               0, true);
        c.text(811, 387, 13, Muted, "Installed bonus");
        c.text(1105, 387, 13, Muted, row.level >= def.maxLevel ? "Maximum reached" : "After upgrade");
        for (int j = 0; j < def.maxLevel; j++)
            c.rect(811 + j * 398.f / def.maxLevel, 429, 398.f / def.maxLevel - 2, 6,
                   j < row.level ? Amber : IM_COL32(47, 61, 77, 255));
        c.text(811, 450, 13, Muted, TextFormat("Level %d / %d", row.level, def.maxLevel));
        c.text(1114, 450, 13, Muted, TextFormat("+%.0f%% per level", def.bonusPerLevel));
        const char* install = row.level >= def.maxLevel  ? "Fully upgraded"
                              : vm.ec < def.costPerLevel ? "Not enough EC"
                                                         : "Install upgrade";
        if (c.button("##install", install, 811, 489, 398, 52, true, false, hasMeta_ && row.canBuy, 17))
            onBuyClick(selectedBranch_);
        c.text(1128, 505, 16, row.canBuy ? IM_COL32(16, 23, 34, 255) : Muted, TextFormat("%d EC", def.costPerLevel));
        if (!purchaseError_.empty())
            c.text(811, 553, 13, Coral, purchaseError_.c_str(), 390);
        else if (vm.ec < def.costPerLevel && row.level < def.maxLevel)
            c.text(811, 553, 13, IM_COL32(255, 192, 167, 255),
                   TextFormat("Need %d more EC to install.", def.costPerLevel - vm.ec), 390);
        c.rect(42, 568, 705, 72, IM_COL32(16, 28, 42, 255), IM_COL32(82, 103, 126, 255));
        c.text(55, 586, 13, Paper, "Change your build");
        c.text(55, 609, 13, Muted, "Sell all upgrades for 90% of invested EC.");
        if (c.button("##respec", TextFormat("Sell all  %d EC", vm.totalSpent * 9 / 10), 591, 582, 142, 43, false, false,
                     hasMeta_ && vm.totalSpent > 0, 14))
            ImGui::OpenPopup("Sell all upgrades");
        const bool modalWasOpen = ImGui::IsPopupOpen("Sell all upgrades");
        const auto pos = c.point(640, 360);
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always, {.5f, .5f});
        ImGui::SetNextWindowSize({550 * c.layout.scale, 0}, ImGuiCond_Always);
        if (ImGui::BeginPopupModal("Sell all upgrades", nullptr,
                                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("Sell all %d installed levels? Weapon unlocks remain available.", total);
            ImGui::Spacing();
            ImGui::TextColored(kAccentGold, "90%% refund: %d EC", vm.totalSpent * 9 / 10);
            ImGui::Spacing();
            if (ImGui::Button("Keep upgrades"))
                ImGui::CloseCurrentPopup();
            ImGui::SameLine();
            if (ImGui::Button("Sell all upgrades")) {
                onRespecClick();
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                ImGui::CloseCurrentPopup();
                close = false;
            }
            const auto p = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize(), m = ImGui::GetIO().MousePos;
            if (!ImGui::IsWindowAppearing() && ImGui::IsMouseClicked(0) &&
                (m.x < p.x || m.y < p.y || m.x > p.x + sz.x || m.y > p.y + sz.y))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            close = false;
        }
        const bool backClicked = c.back();
        close = (!modalWasOpen && (backClicked || c.rimClicked())) || close;
    }
    if (close)
        hide();
}
