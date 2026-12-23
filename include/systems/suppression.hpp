#pragma once

#include "flecs.h"

// Starts Suppression: cancels every enemy skill that is mid-way (windups, lunges,
// charges, telegraphs, carried rocks) and delays each enemy's next shot or cast by
// a random grace so the whole field does not resume on the same frame. The
// blocking itself is IsSuppressedFor(); this only prepares the enemies.
void BeginSuppression(flecs::world& world, float graceMin, float graceMax);
