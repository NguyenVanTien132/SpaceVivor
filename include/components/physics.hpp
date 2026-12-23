#pragma once

// Last actual integration segment, invalid for newly spawned/recycled objects.
struct MotionSegmentComponent {
    float x = 0.f, y = 0.f;
    bool valid = false;
};

struct HitboxComponent {
    float radius = 10.f;
};

struct SeparationForceComponent {};
