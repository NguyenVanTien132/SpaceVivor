#pragma once
#include "flecs.h"
#include <cstdint>
#include "components/gameplay.hpp" // for PlayerWeapons, kMaxWeaponSlots
#include "data/data_types.hpp"     // for WeaponDef

void RegisterWeaponSystem(flecs::world& world);

// Reset run-scoped weapon-system state (group-id counter + RNGs) so that
// Tests may pass a fixed seed; normal runs pass a fresh per-run seed.
void ResetWeaponSystemState(uint64_t seed = 0xDEADBEEFCAFE1234ULL);

// Give a weapon to the player and handle the three-copy merge into the ultimate.
// 1st/2nd copy: added as an independent slot (fires on its own cooldown).
// 3rd copy: removes the 2 existing copies and adds 1 Ultimate slot instead.
// Returns true if an Ultimate merge was triggered.
bool GiveWeapon(PlayerWeapons& pw, int defId);

// Spawn three weapon pickups just outside the camera viewport.
// Entities are distinct weapons, placed 120 degrees apart around the camera center.
// Returns the group ID used to link the 3 entities for group-despawn on pickup.
int SpawnWeaponSet(flecs::world& world, float bossX, float bossY, bool forceSpawn = false,
                   WeaponQueueState* pWqs = nullptr);

// Seed Gun helper: fire bullets from (x, y) using the weapon def.
// Called from CombatSystem on enemy death when onKillShotChance passes.
void fireWeaponOnKill(float x, float y, const WeaponDef& def, float weaponFamilyDamageMult = 1.f);
