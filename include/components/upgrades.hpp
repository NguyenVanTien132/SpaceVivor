#pragma once

#include <cstdint>

// Active upgrade card pool — 15 cards, all with real gameplay effects.
enum class UpgradeID : uint8_t {
    RageCore = 0,
    WeaponSynergy = 1,
    XPAmplifier = 2,
    MedDropBoost = 3,
    DashCDR = 4,
    DashDuration = 5,
    GhostForm = 6,
    AllDMG = 7,
    AllCDR = 8,
    Revive = 9,
    TwinVolley = 10,
    PiercingRounds = 11,
    BlastRounds = 12,
    PointBlank = 13,
    FrostRounds = 14,
    COUNT
};

constexpr int kUpgradeCount = static_cast<int>(UpgradeID::COUNT);

struct UpgradeDef {
    UpgradeID id;
    bool isOneTime;
    const char* name;
    const char* desc;
};

static const UpgradeDef kUpgradeDefs[kUpgradeCount] = {
    // Numeric descriptions are formatted from live tuning by FormatUpgradeDesc.
    {UpgradeID::RageCore, false, "RAGE CORE", "More damage while health is low."},
    {UpgradeID::WeaponSynergy, false, "WEAPON SYNERGY", "Damage scales with weapon cards held."},
    {UpgradeID::XPAmplifier, false, "XP AMPLIFIER", "Earn more experience from gems."},
    {UpgradeID::MedDropBoost, false, "MED DROP+", "Health pickups drop more often."},
    {UpgradeID::DashCDR, false, "DASH CDR", "Recover dash sooner."},
    {UpgradeID::DashDuration, false, "DASH DURATION", "Each dash lasts longer."},
    {UpgradeID::GhostForm, false, "COMPACT HULL", "Smaller collision radius; no phasing or stealth."},
    {UpgradeID::AllDMG, false, "ALL DMG", "All weapons deal more damage."},
    {UpgradeID::AllCDR, false, "ALL CDR", "All weapons recover sooner."},
    {UpgradeID::Revive, true, "REVIVE", "Survive one death per flight."},
    {UpgradeID::TwinVolley, false, "TWIN VOLLEY", "Volleys sometimes fire an extra bullet."},
    {UpgradeID::PiercingRounds, false, "PIERCING ROUNDS", "Bullets sometimes pierce one more target."},
    {UpgradeID::BlastRounds, false, "BLAST ROUNDS", "Hits sometimes detonate a small blast."},
    {UpgradeID::PointBlank, false, "POINT BLANK", "More damage to targets close to the ship."},
    {UpgradeID::FrostRounds, false, "FROST ROUNDS", "Hits slow the target."},
};

struct PlayerUpgrades {
    uint8_t stacks[kUpgradeCount] = {};
};
