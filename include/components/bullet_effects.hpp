#pragma once

#include <cstdint> // for uint64_t (entity ID type)

// Bullet effects framework.
// All component types for the tag-based bullet effect system.
// Bullet entities receive these data components at spawn (based on WeaponDef.effects).
// Enemy entities receive status components when hit.
// Zone/field entities carry their own state components.

// Bullet-attached effect data

// Pierce: bullet passes through up to 'remaining' enemies before being destroyed.
// hitSet tracks entity IDs already struck so the same enemy isn't re-hit across frames.
struct PierceData {
    int remaining = 1;
    static constexpr int kMaxTracked = 128;
    uint64_t hitSet[kMaxTracked] = {}; // stores ecs_entity_t (uint64_t) IDs
    int hitCount = 0;
};

// Ricochet: bullet reflects off enemy surface on hit. Each bounce increments
// bullet speed by speedMult and consumes one charge; destroyed at zero charges.
struct RicochetData {
    int remaining = 1;
    float speedMult = 0.08f; // fraction of current speed added per bounce
    float blastRadius = 0.f; // small blast around each enemy hit, 0 = none
};

// AOE: on bullet destruction (hit or lifetime end), deal radius-based AoE damage.
// triggerOnExpiry: true = explode on lifetime end OR hit; false = only on hit.
struct AOEData {
    float radius = 30.f;
    // Normal bullets: multiplier on BulletComponent.damage. Decoy Ultimate:
    // fraction of each non-Boss enemy's max HP (0.5 = 50%).
    float damageMult = 1.f;
    bool triggerOnExpiry = true; // false = only explode on enemy collision, not on timeout
};

// Decoy: the bullet entity acts as a priority target for enemies inside radius.
// Does not deal damage itself; each enemy chooses its nearest eligible decoy.
struct DecoyData {
    float radius = 200.f; // attraction radius around the decoy bullet
};

// BlackHole: on hit or expiry the bullet opens a player black hole. Its blast
// damage grows with the number of objects (enemies, enemy bullets, gems) caught.
struct BlackHoleBulletData {
    float perObjectBonus = 0.01f; // damage bonus per object caught
    float maxBonus = 3.f;         // cap on the total bonus
    float sizeScale = 1.f;        // multiplies the hole's radii
};

// Enhanced bullet effects.

// CriticalHit: on hit, X% chance to multiply damage by 'multiplier'.
// Short Gun: normal 10% x1.5, ultimate 40% x2.5.
struct CriticalHitData {
    float chance = 0.1f;
    float multiplier = 1.5f;
};
