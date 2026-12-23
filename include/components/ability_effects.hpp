#pragma once

// World-wide effects started by a ship's active ability. A singleton on the
// world; read only through the helpers in systems/ability_effects.hpp.
struct ActiveAbilityEffects {
    float overclockRemaining = 0.f;
    float overclockHaste = 1.f; // weapon cooldown tick multiplier while active
    float freezeRemaining = 0.f;
    float suppressRemaining = 0.f;
    float suppressBossRemaining = 0.f; // bosses may be suppressed for less time
};
