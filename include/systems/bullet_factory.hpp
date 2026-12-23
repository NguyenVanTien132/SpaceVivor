#pragma once

#include "data/data_types.hpp"

#include "flecs.h"

// fromOnKill marks bullets released by an on-kill burst (Seed Gun): they may
// pierce but never roll a blast.
void SpawnPlayerBullet(float px, float py, float vx, float vy, const WeaponDef& def, int linkGroup = 0,
                       float weaponFamilyDamageMult = 1.f, bool fromOnKill = false);
void ResetBulletFactoryState(uint64_t seed);
void FireWeaponOnKillBurst(float x, float y, const WeaponDef& def, uint64_t& rng, float weaponFamilyDamageMult = 1.f);
