#pragma once

#include "components/gameplay.hpp"
#include "data/data_types.hpp"

#include <string>
#include <vector>

bool GiveWeaponByDef(PlayerWeapons& pw, const WeaponDef& def);

// Total logical weapon cards represented by the current slots. An Ultimate
// occupies one slot but retains the three cards consumed to create it.
int CountWeaponCards(const PlayerWeapons& pw);

// Per-family overflow bonus. Each stack compounds by 5%: 1.05^stacks.
float WeaponFamilyDamageMultiplier(const PlayerWeapons& pw, int baseDefId);

// Resolve an Ultimate definition back to the regular weapon family that owns
// it. Returns def.id for regular weapons and -1 for an unknown definition.
int WeaponFamilyBaseDefId(const WeaponDef& def, const std::vector<WeaponDef>& allWeapons);

// Damage represented by one projectile when estimating boss DPS. Decoys never
// damage bosses; an on-hit AOE adds its configured damage to the direct hit.
float WeaponBossDamagePerProjectileMult(const WeaponDef& def, float defaultAoeDamageMult);

// Select one candidate using the configured Common/Rare/Epic
// boss-drop weights. Returns -1 for an empty candidate list. weightScales, when
// given, multiplies each candidate's rarity weight (same order as rarities).
int SelectWeightedWeaponCandidateIndex(const std::vector<WeaponRarity>& rarities, const PlayerData& player,
                                       float unitRoll, const std::vector<float>& weightScales = {});

// Cards of one family held in slots: regular copies plus the three cards an
// Ultimate of that family keeps.
int CountFamilyWeaponCards(const PlayerWeapons& pw, const WeaponDef& def);

// A family already held as 6 or more cards drops at half its rarity weight, so
// one weapon does not keep filling the screen with its bullets.
float WeaponDropWeightScale(const WeaponDef& def, const PlayerWeapons& owned);

// Free starter weapons are always eligible. Paid weapons only enter boss-drop
// offers after their persistent Arsenal unlock has been purchased.
bool IsWeaponUnlockedForDrop(const WeaponDef& def, const std::vector<std::string>& unlockedWeaponKeys);

// At capacity a pickup only strengthens its held family. Do not offer a
// family absent from the inventory, where that overflow bonus has no effect.
bool IsWeaponUsefulForDrop(const WeaponDef& def, const PlayerWeapons& owned);

// Remove one logical copy of a regular weapon. If the regular weapon is not
// present but its ultimate is, reverse the merge into two regular copies.
bool RemoveWeaponByBaseDef(PlayerWeapons& pw, const WeaponDef& baseDef);
