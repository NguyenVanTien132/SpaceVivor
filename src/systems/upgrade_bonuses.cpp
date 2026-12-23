#include "systems/upgrade_bonuses.hpp"
#include "components/player_ship.hpp"
#include "data/data_registry.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

UpgradeBonuses gUpgradeBonuses;
float gPlayerHPFrac = 1.f;
int gPlayerWeaponCount = 0;
float gPlayerX = 0.f;
float gPlayerY = 0.f;

namespace {
// Base chances granted by the flown ship's passive; CombatSystem refreshes them.
float sShipVolley = 0.f;
float sShipPierce = 0.f;
float sShipBlast = 0.f;
} // namespace

// All per-stack strengths come from upgrades.json. UpgradeTuningData's defaults
// are the values the game shipped with, so this behaves identically when the
// registry has not been loaded — which is the case in the pure-logic tests.
static const UpgradeTuningData& tuning() {
    return gDataRegistry.getUpgradeTuning();
}

void RecomputeUpgradeBonuses(const PlayerUpgrades& upgrades) {
    auto stk = [&](UpgradeID id) -> float {
        return static_cast<float>(upgrades.stacks[static_cast<int>(id)]);
    };
    const UpgradeTuningData& t = tuning();

    gUpgradeBonuses.allDamageMult = 1.f + t.allDamagePerStack * stk(UpgradeID::AllDMG);
    gUpgradeBonuses.rageCoreStacks = static_cast<int>(stk(UpgradeID::RageCore));
    gUpgradeBonuses.weaponSynergyStacks = static_cast<int>(stk(UpgradeID::WeaponSynergy));
    gUpgradeBonuses.allCDRMult = std::max(t.allCdrFloor, 1.f - t.allCdrPerStack * stk(UpgradeID::AllCDR));
    gUpgradeBonuses.xpMult = 1.f + t.xpPerStack * stk(UpgradeID::XPAmplifier);
    gUpgradeBonuses.ghostFormRadiusMult =
        std::max(t.ghostFormFloor, 1.f - t.ghostFormPerStack * stk(UpgradeID::GhostForm));
    gUpgradeBonuses.dashCDRMult = std::max(t.dashCdrFloor, 1.f - t.dashCdrPerStack * stk(UpgradeID::DashCDR));
    gUpgradeBonuses.dashDurationMult = 1.f + t.dashDurationPerStack * stk(UpgradeID::DashDuration);
    // hpDropRateMult < 1: inverse convention — MedDropBoost reduces the drop rate threshold
    // (more health drops). Differs from other *Mult fields which are all >= 1 for positive effects.
    gUpgradeBonuses.hpDropRateMult = std::pow(1.f / t.medDropBase, stk(UpgradeID::MedDropBoost));

    gUpgradeBonuses.cardVolleyChance = t.twinVolleyPerStack * stk(UpgradeID::TwinVolley);
    gUpgradeBonuses.cardPierceChance = t.piercingPerStack * stk(UpgradeID::PiercingRounds);
    gUpgradeBonuses.cardBlastChance = t.blastPerStack * stk(UpgradeID::BlastRounds);
    gUpgradeBonuses.pointBlankStacks = static_cast<int>(stk(UpgradeID::PointBlank));
    gUpgradeBonuses.frostStacks = static_cast<int>(stk(UpgradeID::FrostRounds));

    gUpgradeBonuses.reviveAvailable = stk(UpgradeID::Revive) > 0.f;
    // reviveConsumed is NOT reset here; it persists until ResetUpgradeBonuses().
}

void ResetUpgradeBonuses() {
    gUpgradeBonuses = UpgradeBonuses{};
    gPlayerHPFrac = 1.f;
    gPlayerWeaponCount = 0;
    gPlayerX = 0.f;
    gPlayerY = 0.f;
    sShipVolley = sShipPierce = sShipBlast = 0.f;
}

void SetActiveShipPassive(PlayerShipId id) {
    const UpgradeTuningData& t = tuning();
    sShipVolley = sShipPierce = sShipBlast = 0.f;
    switch (GetPlayerShipDefinition(id).passiveKind) {
    case ShipPassiveKind::ExtraBullet:
        sShipVolley = t.shipVolleyBase;
        break;
    case ShipPassiveKind::Pierce:
        sShipPierce = t.shipPierceBase;
        break;
    case ShipPassiveKind::Blast:
        sShipBlast = t.shipBlastBase;
        break;
    }
}

void FormatShipPassiveDesc(PlayerShipId id, char* out, size_t outSize) {
    if (!out || outSize == 0)
        return;
    const UpgradeTuningData& t = tuning();
    auto pct = [](float v) {
        return static_cast<int>(std::lround(v * 100.f));
    };
    switch (GetPlayerShipDefinition(id).passiveKind) {
    case ShipPassiveKind::ExtraBullet:
        std::snprintf(out, outSize, "%d%% chance a volley fires an extra bullet.", pct(t.shipVolleyBase));
        break;
    case ShipPassiveKind::Pierce:
        std::snprintf(out, outSize, "%d%% chance a bullet pierces one more target.", pct(t.shipPierceBase));
        break;
    case ShipPassiveKind::Blast:
        std::snprintf(out, outSize, "%d%% chance a hit detonates a small blast.", pct(t.shipBlastBase));
        break;
    }
}

float VolleyChance() {
    return std::clamp(sShipVolley + gUpgradeBonuses.cardVolleyChance, 0.f, 1.f);
}

float PierceChance() {
    return std::clamp(sShipPierce + gUpgradeBonuses.cardPierceChance, 0.f, 1.f);
}

float BlastChance() {
    return std::clamp(sShipBlast + gUpgradeBonuses.cardBlastChance, 0.f, 1.f);
}

float PointBlankDamageMult(float edgeDistance) {
    if (gUpgradeBonuses.pointBlankStacks <= 0)
        return 1.f;
    const UpgradeTuningData& t = tuning();
    if (edgeDistance > t.pointBlankRange)
        return 1.f;
    return 1.f + t.pointBlankPerStack * static_cast<float>(gUpgradeBonuses.pointBlankStacks);
}

float FrostSlowMultiplier() {
    if (gUpgradeBonuses.frostStacks <= 0)
        return 1.f;
    const UpgradeTuningData& t = tuning();
    return std::max(t.frostFloor, 1.f - t.frostSlowPerStack * static_cast<float>(gUpgradeBonuses.frostStacks));
}

int EffectiveUpgradeStackCap(UpgradeID id) {
    const UpgradeTuningData& t = tuning();
    auto reductionCap = [](float perStack, float floor) {
        if (perStack <= 0.f || floor >= 1.f)
            return 0;
        const float usefulRange = std::max(0.f, 1.f - floor);
        return std::clamp(static_cast<int>(std::ceil(usefulRange / perStack - 1e-5f)), 0, 255);
    };

    switch (id) {
    case UpgradeID::AllCDR:
        return reductionCap(t.allCdrPerStack, t.allCdrFloor);
    case UpgradeID::DashCDR:
        return reductionCap(t.dashCdrPerStack, t.dashCdrFloor);
    case UpgradeID::GhostForm:
        return reductionCap(t.ghostFormPerStack, t.ghostFormFloor);
    case UpgradeID::Revive:
        return 1;
    case UpgradeID::TwinVolley:
        return std::clamp(t.twinVolleyCap, 0, 255);
    case UpgradeID::PiercingRounds:
        return std::clamp(t.piercingCap, 0, 255);
    case UpgradeID::BlastRounds:
        return std::clamp(t.blastCap, 0, 255);
    case UpgradeID::PointBlank:
        return std::clamp(t.pointBlankCap, 0, 255);
    case UpgradeID::FrostRounds:
        return reductionCap(t.frostSlowPerStack, t.frostFloor);
    default:
        return 255;
    }
}

bool CanAddUpgradeStack(UpgradeID id, const PlayerUpgrades& upgrades) {
    const int index = static_cast<int>(id);
    if (index < 0 || index >= kUpgradeCount)
        return false;
    return static_cast<int>(upgrades.stacks[index]) < EffectiveUpgradeStackCap(id);
}

void FormatUpgradeDesc(UpgradeID id, char* out, size_t outSize) {
    if (!out || outSize == 0)
        return;
    const UpgradeTuningData& t = tuning();
    auto pct = [](float v) {
        return static_cast<int>(std::lround(v * 100.f));
    };

    switch (id) {
    case UpgradeID::Revive:
        std::snprintf(out, outSize, "Survive one death: revive %d HP + %.1fs invincibility.",
                      static_cast<int>(std::lround(gDataRegistry.getPlayer().reviveHpRestore)),
                      static_cast<double>(gDataRegistry.getPlayer().reviveIframeDuration));
        break;
    case UpgradeID::RageCore:
        std::snprintf(out, outSize, "HP < %d%%: all damage +%d%% per stack.", pct(t.rageCoreHpThreshold),
                      pct(t.rageCorePerStack));
        break;
    case UpgradeID::WeaponSynergy:
        if (std::abs(t.weaponSynergyPerStack * 100.f - std::round(t.weaponSynergyPerStack * 100.f)) > 0.01f) {
            std::snprintf(out, outSize, "+%.1f%% damage per weapon card held.",
                          static_cast<double>(t.weaponSynergyPerStack * 100.f));
        } else {
            std::snprintf(out, outSize, "+%d%% damage per weapon card held.", pct(t.weaponSynergyPerStack));
        }
        break;
    case UpgradeID::XPAmplifier:
        std::snprintf(out, outSize, "Gem XP gained +%d%% per stack.", pct(t.xpPerStack));
        break;
    case UpgradeID::MedDropBoost:
        std::snprintf(out, outSize, "Health pickup drop rate x%.2f per stack.", static_cast<double>(t.medDropBase));
        break;
    case UpgradeID::DashCDR:
        std::snprintf(out, outSize, "Dash cooldown -%d%% per stack.", pct(t.dashCdrPerStack));
        break;
    case UpgradeID::DashDuration:
        std::snprintf(out, outSize, "Dash duration +%d%% per stack.", pct(t.dashDurationPerStack));
        break;
    case UpgradeID::GhostForm:
        std::snprintf(out, outSize, "Collision radius -%d%% per stack.", pct(t.ghostFormPerStack));
        break;
    case UpgradeID::AllDMG:
        std::snprintf(out, outSize, "All weapons: damage +%d%% per stack.", pct(t.allDamagePerStack));
        break;
    case UpgradeID::AllCDR:
        std::snprintf(out, outSize, "All weapons: cooldown -%d%% per stack (max -%d%%).", pct(t.allCdrPerStack),
                      pct(1.f - t.allCdrFloor));
        break;
    case UpgradeID::TwinVolley:
        std::snprintf(out, outSize, "+%d%% chance a volley fires an extra bullet.", pct(t.twinVolleyPerStack));
        break;
    case UpgradeID::PiercingRounds:
        std::snprintf(out, outSize, "+%d%% chance a bullet pierces one more target.", pct(t.piercingPerStack));
        break;
    case UpgradeID::BlastRounds:
        std::snprintf(out, outSize, "+%d%% chance a hit detonates a blast for %d%% damage.", pct(t.blastPerStack),
                      pct(t.blastDamageMult));
        break;
    case UpgradeID::PointBlank:
        std::snprintf(out, outSize, "+%d%% damage per stack to close targets.", pct(t.pointBlankPerStack));
        break;
    case UpgradeID::FrostRounds:
        std::snprintf(out, outSize, "Hits slow targets %d%% per stack for %.1fs.", pct(t.frostSlowPerStack),
                      static_cast<double>(t.frostSeconds));
        break;
    default:
        std::snprintf(out, outSize, "%s", kUpgradeDefs[static_cast<int>(id)].desc);
        break;
    }
}

float ComputeUpgradeDmgMult() {
    const UpgradeTuningData& t = tuning();
    float dmgMult = gUpgradeBonuses.allDamageMult;
    if (gUpgradeBonuses.rageCoreStacks > 0 && gPlayerHPFrac < t.rageCoreHpThreshold)
        dmgMult *= 1.f + t.rageCorePerStack * static_cast<float>(gUpgradeBonuses.rageCoreStacks);
    if (gUpgradeBonuses.weaponSynergyStacks > 0 && gPlayerWeaponCount > 0)
        dmgMult *= 1.f + t.weaponSynergyPerStack *
                             static_cast<float>(gPlayerWeaponCount * gUpgradeBonuses.weaponSynergyStacks);
    return dmgMult;
}
