#pragma once

#include <array>
#include <cstdint>

// Screen noise driven by a boss that carries the Noise skill: drifting fog.
//
// A handful of fog clouds wander over the view. Each has its own random size, heading, speed, hue
// phase and breathing rate, lives for several seconds (fading in and out) and is replaced by a new
// one somewhere else. A cloud cross-fades between two baked puff shapes while it breathes, so it
// seems to churn instead of just fading. The threat level raises the cloud count, size, opacity and
// speed (see ScreenNoiseTuning); a boss that dies lets the whole fog fade out gradually.
//
// Readability guard: the player must never be hidden by an unavoidable threat. Around the view
// centre (where the camera keeps the ship) the combined opacity of all clouds is capped at
// `safeCoverage` < 1, whatever the count and size, by scaling the clouds that overlap it.
//
// This module is pure simulation. The clouds are drawn by DrawScreenOverlays
// (render/screen_overlay_renderer.cpp) with the baked vfx_fog_puff_* sprites, on the HUD target.

struct ScreenNoiseTuning {
    float blendSeconds = 1.5f; // rise time from nothing to the full fog
    float decaySeconds = 6.0f; // time for the fog to fade after the boss dies
    float viewWidth = 960.f;   // the fog lives in the render-target pixel space
    float viewHeight = 540.f;
    int cloudCount = 5;        // clouds alive at once (<= kMaxClouds)
    float diameterMin = 320.f; // px, a whole multiple of the 160 px puff
    float diameterMax = 480.f;
    float speed = 22.f;        // px/s, the typical drift speed
    float alphaMax = 0.45f;    // opacity of a cloud's core band at the top of its breath
    float lifeMin = 7.f;       // seconds a cloud lives
    float lifeMax = 13.f;
    float safeCoverage = 0.4f; // cap on the opacity at the centre of the view, 0..1
    float safeRadius = 150.f;  // the cap also holds this far from the centre (four more probe points)
};

constexpr int kMaxFogClouds = 24;

// One cloud as the renderer draws it. Positions are view pixels, the cloud is centred there.
struct FogCloud {
    float x = 0.f, y = 0.f;
    float vx = 0.f, vy = 0.f;
    float diameter = 300.f; // px, the visible span of the puff texture
    float alpha = 0.f;      // 0..1, final opacity including life, breath, level and the centre guard
    float mix = 0.f;        // 0..1, share of puffB in the cross-fade (puffA gets 1 - mix)
    float hue = 230.f;      // degrees, the rim band; the core band wears the opposite hue (460 - hue)
    int puffA = 0, puffB = 1;
    // simulation state
    float age = 0.f, life = 0.f;
    float breathPhase = 0.f, breathRate = 1.f;
    float huePhase = 0.f;
    float turn = 0.f; // heading drift, rad/s
    float baseAlpha = 0.f; // opacity before the centre guard
    bool alive = false;
};

class ScreenNoiseController {
public:
    static constexpr int kPuffVariants = 4;

    void reset(uint64_t seed);
    // driven: a live boss with the Noise skill exists this frame.
    void update(float dt, bool driven, const ScreenNoiseTuning& tuning);

    int cloudCount() const { return count_; }
    const std::array<FogCloud, kMaxFogClouds>& clouds() const { return clouds_; }
    // Overall fog level 0..1: rises while driven, decays afterwards.
    float level() const { return level_; }
    // Monotonic clock; frozen while the game is paused.
    float time() const { return time_; }
    bool active() const { return level_ > 0.f; }

    // Upper bound of the fog opacity at a view point: every cloud whose solid core reaches it adds its
    // alpha. Used by the centre guard and by the tests.
    float coverageBound(float px, float py) const;

private:
    void spawn(FogCloud& c, const ScreenNoiseTuning& tuning, bool anywhere);
    void applyCentreGuard(const ScreenNoiseTuning& tuning);

    ScreenNoiseTuning tuning_{};
    uint64_t rng_ = 0x2545F4914F6CDD1DULL;
    std::array<FogCloud, kMaxFogClouds> clouds_{};
    int count_ = 0;
    float level_ = 0.f;
    float time_ = 0.f;
    bool engaged_ = false;
};

ScreenNoiseController& GetScreenNoise();
