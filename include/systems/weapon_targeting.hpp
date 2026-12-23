#pragma once

#include "components/combat.hpp"
#include "components/physics.hpp"
#include "components/transform.hpp"
#include "data/data_types.hpp"

#include "flecs.h"

using WeaponTargetQuery = flecs::query<const TransformComponent, const HitboxComponent, const HPComponent>;

bool ResolveWeaponTarget(TargetingType targeting, float px, float py, float pvx, float pvy,
                         const WeaponTargetQuery& qEnemies, uint64_t& rng, float& dx, float& dy);

// Bosses are always shot first by LineMaxBossFirst weapons.
using BossTargetQuery = flecs::query<const TransformComponent, const HitboxComponent, const HPComponent>;
// Aims straight at the nearest living boss whose edge is within shotRange, leading its movement for a shot of
// bulletSpeed. False when no boss is in range.
bool ResolveBossShot(float px, float py, float bulletSpeed, float shotRange, const BossTargetQuery& qBosses, float& dx,
                     float& dy);
