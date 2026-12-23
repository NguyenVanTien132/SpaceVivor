#include "ui/imgui_weapons_arsenal.hpp"
#include "input/input_manager.hpp"
#include "components/meta_progression.hpp"
#include "components/bullet_effects.hpp"
#include "components/tags.hpp"
#include "core/math_constants.hpp"
#include "data/data_registry.hpp"
#include "progression/progression_manager.hpp"
#include "progression/progression_service.hpp"
#include "render/ui_textures.hpp"
#include "ui/imgui_theme.hpp"
#include "ui/presentation_labels.hpp"

#include "imgui.h"
#include "rlImGui.h"
#include <raylib.h>
#include <algorithm>
#include <string>

ImGuiWeaponsArsenal gImGuiWeaponsArsenal;

namespace {
struct WeaponText {
    std::string description;
    std::string effect;
};

// Player-facing description and special-effect line for one weapon form.
WeaponText DescribeWeapon(const WeaponDef& w, int family) {
    WeaponText text;
    const float spreadDeg = w.spreadAngle * (180.f / kPI);
    if (w.onKillOnly) {
        text.description =
            TextFormat("%d random shots originate at the defeated enemy. No periodic firing.", w.bulletCount);
        text.effect = TextFormat("%.0f%% chance on kill. No periodic fire interval.", w.onKillShotChance * 100);
    } else if (family == 6) {
        text.description =
            TextFormat("A moving decoy lasting %.0f seconds, fired opposite your movement.", w.bulletLifetime);
        // Both lines read the numbers the bullet gets, with the fallbacks of AttachEffects in bullet_factory.cpp.
        const auto& defaults = gDataRegistry.getBulletEffectDefaults();
        float attractRadius = defaults.decoyAttractRadius;
        const EffectDef* blast = nullptr;
        for (const EffectDef& e : w.effects) {
            if (e.type == BulletEffectType::Decoy && e.p2 > 0.f)
                attractRadius = e.p2;
            else if (e.type == BulletEffectType::AOE && e.p3 >= 0.5f)
                blast = &e;
        }
        text.effect =
            TextFormat("No contact damage. Enemies within radius %.0f target the moving decoy.", attractRadius);
        if (blast)
            text.effect += TextFormat(" On expiry: %.0f%% max-HP damage in radius %.0f; bosses excluded.",
                                      (blast->p2 > 0.f ? blast->p2 : defaults.aoeDamageMult) * 100,
                                      blast->p1 > 0.f ? blast->p1 : defaults.aoeRadius);
    } else if (family == 3) {
        text.description =
            TextFormat("%d explosive projectiles. Volley spread: %.0f degrees.", w.bulletCount, spreadDeg);
    } else if (family == 2) {
        text.description = TextFormat("%d piercing projectile(s), aimed into the most crowded sector.", w.bulletCount);
    } else if (family == 5) {
        text.description = "Surface reflections. Does not seek a new target.";
    } else if (family == 7) {
        text.description =
            TextFormat("Fires a gravity singularity that pulls and crushes enemies in its vortex.");
    } else {
        text.description =
            TextFormat("%d projectiles over %.0f degrees. Fires automatically.", w.bulletCount, spreadDeg);
    }
    if (!w.onKillOnly && family != 6) {
        for (const auto& e : w.effects) {
            switch (e.type) {
            case BulletEffectType::Pierce:
                text.effect =
                    TextFormat("Passes through up to %.0f distinct targets per projectile.",
                               std::min(e.p1, static_cast<float>(PierceData::kMaxTracked)));
                break;
            case BulletEffectType::Ricochet:
                text.effect = TextFormat("%.0f reflections. Speed +%.0f%% per hit. Each hit also blasts nearby enemies "
                                         "(radius %.0f) for %.0f%% of the hit damage.",
                                         e.p1, e.p2 * 100, e.p3,
                                         gDataRegistry.getBulletEffectDefaults().ricochetBlastDamageFraction * 100);
                break;
            case BulletEffectType::AOE:
                text.effect = TextFormat("Explosion radius %.0f. Explodes on impact or lifetime expiry.", e.p1);
                break;
            case BulletEffectType::CriticalHit:
                text.effect = TextFormat("%.0f%% critical chance. Critical damage x%.1f.", e.p1 * 100, e.p2);
                break;
            case BulletEffectType::BlackHole:
                text.effect = TextFormat("Opens a black hole that pulls enemies, enemy shots and gems. Blast +%.1f%% "
                                         "per object caught, up to +%.0f%%.",
                                         e.p1 * 100, e.p2 * 100);
                break;
            default:
                break;
            }
        }
    }
    if (w.extraShotChance > 0)
        text.effect = TextFormat("%.0f%% chance for %d extra shots within the spread.", w.extraShotChance * 100,
                                 w.extraShotCount);
    return text;
}
} // namespace

void ImGuiWeaponsArsenal::refreshMeta() {
    cachedEc_ = 0;
    cachedUnlocked_.clear();
    if (!world_)
        return;
    world_->query_builder<const MetaProgressionData>().with<PlayerTag>().build().each(
        [&](const MetaProgressionData& m) {
            cachedEc_ = m.ec;
            cachedUnlocked_ = m.unlockedWeapons;
        });
}

void ImGuiWeaponsArsenal::show() {
    if (open_)
        return;
    refreshMeta();
    errorMsg_.clear();
    // Default the detail panel to the first weapon so it is never blank.
    const auto& weapons = gDataRegistry.getAllWeapons();
    selectedWeaponId_ = weapons.empty() ? -1 : weapons.front().id;
    open_ = true;
}

void ImGuiWeaponsArsenal::hide() {
    if (!open_)
        return;
    open_ = false;
}

void ImGuiWeaponsArsenal::onUnlockClick(const std::string& weaponKey) {
    const WeaponDef* entry = nullptr;
    for (const auto& w : gDataRegistry.getAllWeapons()) {
        if (w.key == weaponKey) {
            entry = &w;
            break;
        }
    }
    if (!entry)
        return;
    if (cachedEc_ < entry->unlockCost)
        return;
    bool owned = std::find(cachedUnlocked_.begin(), cachedUnlocked_.end(), weaponKey) != cachedUnlocked_.end();
    if (owned)
        return;

    errorMsg_.clear();

    const WeaponUnlockResult result = gProgression.unlockWeapon(weaponKey);
    if (result.ok) {
        if (world_)
            gProgressionService.applyWeaponUnlockToWorld(*world_, weaponKey, result.ecRemaining);
        cachedEc_ = result.ecRemaining;
        cachedUnlocked_.push_back(weaponKey);
        errorMsg_.clear();
    } else if (result.error == ProgressionError::AlreadyUnlocked) {
        const nlohmann::json& data = gProgression.syncMeta();
        if (world_)
            gProgressionService.applyMetaJsonToWorld(*world_, data);
        refreshMeta();
    } else {
        errorMsg_ = std::string("Error: ") + ProgressionErrorMessage(result.error);
    }
}

void ImGuiWeaponsArsenal::draw() {
    if (!open_)
        return;
    UiTheme::ScreenTransition transition("weapons_arsenal");
    bool close = gInputManager.isActionPressed(VirtualAction::Back) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    {
        UiTheme::Canvas c("##weapons_arsenal", .50f);
        using namespace UiTheme;
        c.title("Arsenal", "Weapons and their ultimate forms.", cachedEc_);
        const auto& weapons = gDataRegistry.getAllWeapons();
        auto owned = [&](const WeaponDef& w) {
            return w.unlockCost <= 0 ||
                   std::find(cachedUnlocked_.begin(), cachedUnlocked_.end(), w.key) != cachedUnlocked_.end();
        };

        // Weapon list: base forms only (ids below kUltimateIdOffset); ultimates show in the detail panel.
        const int baseCount = static_cast<int>(std::count_if(
            weapons.begin(), weapons.end(), [](const WeaponDef& w) { return w.id < kUltimateIdOffset; }));
        const float rowStep = std::min(75.f, 528.f / std::max(1, baseCount));
        const float rowHeight = rowStep - 7.f;
        int row = 0;
        for (const auto& w : weapons) {
            if (w.id >= kUltimateIdOffset)
                continue;
            const float y = 112 + row++ * rowStep;
            const bool selected = w.id == selectedWeaponId_;
            if (c.button(TextFormat("##weapon%d", w.id), "", 42, y, 235, rowHeight, false, selected))
                selectedWeaponId_ = w.id;
            const float iconSize = std::min(42.f, rowHeight - 14.f);
            c.image(GetWeaponIcon(w.id), 54, y + (rowHeight - iconSize) * .5f, iconSize, iconSize);
            const auto name = WeaponDisplayName(w.name);
            c.text(110, y + 10, 16, selected ? Paper : Muted, name.c_str());
            c.text(110, y + rowHeight - 23, 11, Muted,
                   owned(w) ? "UNLOCKED" : TextFormat("LOCKED - %d EC", w.unlockCost));
        }

        const WeaponDef* base = nullptr;
        for (const auto& w : weapons)
            if (w.id == selectedWeaponId_)
                base = &w;
        if (base) {
            const WeaponDef& w =
                ultimate_ && base->ultimateDefId >= 0 ? gDataRegistry.getWeapon(base->ultimateDefId) : *base;
            c.rect(302, 112, 936, 528, IM_COL32(20, 33, 50, 255), IM_COL32(100, 123, 147, 255));
            c.image(GetWeaponIcon(base->id), 325, 129, 54, 54);
            const auto name = WeaponDisplayName(base->name);
            c.text(396, 128, 28, Paper, name.c_str(), 0, true);
            c.text(396, 172, 13, Muted, ultimate_ ? "Ultimate form" : "Standard form");
            if (c.button("##standard", "Standard", 1022, 138, 99, 40, false, !ultimate_, true, 13))
                ultimate_ = false;
            if (c.button("##ultimate", "Ultimate", 1128, 138, 86, 40, false, ultimate_, true, 13))
                ultimate_ = true;

            const WeaponText text = DescribeWeapon(w, base->id);
            c.text(325, 205, 15, Muted, text.description.c_str(), 890);
            c.line(303, 255, 1237, 255, IM_COL32(61, 82, 106, 255));

            const char* labels[] = {"Contact damage",       w.onKillOnly ? "Chance on kill" : "Fire interval",
                                    "Projectiles / volley", "Speed / second",
                                    "Projectile lifetime",  "Volley spread"};
            const std::string values[] = {base->id == 6 ? "-" : TextFormat("%.0f", w.damage),
                                          w.onKillOnly ? TextFormat("%.0f%%", w.onKillShotChance * 100)
                                                       : TextFormat("%.2f s", w.cooldown),
                                          TextFormat("%d", w.bulletCount),
                                          TextFormat("%.0f", w.bulletSpeed),
                                          TextFormat("%.1f s", w.bulletLifetime),
                                          TextFormat("%.0f deg", w.spreadAngle * (180.f / kPI))};
            for (int i = 0; i < 6; i++) {
                const float x = static_cast<float>(325 + (i % 3) * 304), y = static_cast<float>(280 + (i / 3) * 100);
                c.text(x, y, 32, Paper, values[i].c_str(), 0, true);
                c.text(x, y + 44, 13, Muted, labels[i]);
            }

            c.line(303, 495, 1237, 495, IM_COL32(61, 82, 106, 255));
            c.line(325, 515, 325, 552, Amber, 2);
            c.text(338, 520, 14, IM_COL32(223, 207, 184, 255), text.effect.c_str(), 870);

            const char* footer = !errorMsg_.empty() ? errorMsg_.c_str()
                                 : ultimate_        ? "Ultimate forms are obtained during a run."
                                 : owned(*base)     ? "Available in the weapon drop pool."
                                                    : "Unlock to add this weapon to the drop pool.";
            c.text(325, 599, 13, Muted, footer, 550);
            if (!ultimate_ && !owned(*base)) {
                if (c.button("##unlock", TextFormat("Unlock weapon  %d EC", base->unlockCost), 948, 581, 266, 42, true,
                             false, cachedEc_ >= base->unlockCost, 14))
                    onUnlockClick(base->key);
            } else {
                c.text(1100, 596, 12, Mint, ultimate_ ? "ULTIMATE FORM" : "UNLOCKED");
            }
        }
        close = c.back() || c.rimClicked() || close;
    }
    if (close)
        hide();
}
