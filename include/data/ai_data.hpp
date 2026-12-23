#pragma once

// AI steering and targeting config (ai_config.json).

// AI steering config loaded from ai_config.json.
struct AiConfigData {
    float turnRateForceScale = 10.f;      // scaling from turn_rate*speed to max steering force
    float directSeekDashForceMult = 10.f; // dashMaxForce = maxForce * this (direct-seek/pursuit enemies)
    float seekMinDistance = 0.1f;         // zero-vector guard: skip steer if dist < this
    float pursuitInterceptMaxTime = 1.0f; // clamp on intercept lookahead time (seconds)
    int linemaxRaycastCount = 36;         // angular bin count for LineMax weapon targeting
    // "Nearest" targeting measures to the target edge; targets at least this large (bosses) have their
    // distance scaled by largeTargetPriority (<1 = preferred) so a crowd cannot hide a boss from the guns.
    float largeTargetRadius = 1e9f; // 1e9 = feature off unless configured
    float largeTargetPriority = 1.f;
    // LineMax counts a large target (radius >= largeTargetRadius) as this many enemies when it picks the
    // densest line, so a boss is not outvoted by the minions around it. 1 = every target counts once.
    float linemaxLargeTargetWeight = 1.f;
    float playerStandstillThreshold =
        1.f; // speed below which player is considered stationary (Gamma flank->orbit switch)
};
