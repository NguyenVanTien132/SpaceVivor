#pragma once

// Ship active-ability tuning (active_abilities.json). Cooldowns count from the
// moment the effect ends.

struct OverclockData {
    float duration = 4.f;
    float haste = 1.7f; // weapon cooldown tick multiplier while active
    float cooldown = 16.f;
};

struct TimeFreezeData {
    float duration = 3.f;
    float bossDamageTakenMult = 0.5f; // fraction of damage a frozen boss takes
    float cooldown = 20.f;
};

struct SuppressionData {
    float duration = 4.f;
    float bossDurationMult = 1.f;
    float resumeGraceMin = 0.5f; // random per-enemy delay before skills resume
    float resumeGraceMax = 1.5f;
    float cooldown = 22.f;
};

struct ActiveAbilitiesData {
    OverclockData overclock;
    TimeFreezeData timeFreeze;
    SuppressionData suppression;
};
