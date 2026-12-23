#include "systems/screen_noise.hpp"

#include "core/math_constants.hpp"
#include "core/xorshift64.hpp"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kPuffTexels = 160.f; // the baked puff is 160x160 and is drawn at a whole-number scale
constexpr float kFadeSeconds = 1.5f;
constexpr float kHueRadiansPerSecond = 0.7f;
// Opacity weight of a cloud at a point, by its distance in cloud diameters: the puff is solid in its
// core and thins out to nothing at its rim.
constexpr float kCoreRadius = 0.30f, kRimRadius = 0.46f;

float smooth01(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float rangeF(uint64_t& rng, float lo, float hi) { return lo + (hi - lo) * randF(rng); }

float weightAt(const FogCloud& c, float px, float py) {
    const float d = std::hypot(px - c.x, py - c.y) / std::max(1.f, c.diameter);
    if (d <= kCoreRadius)
        return 1.f;
    if (d >= kRimRadius)
        return 0.f;
    return 1.f - (d - kCoreRadius) / (kRimRadius - kCoreRadius);
}
} // namespace

void ScreenNoiseController::reset(uint64_t seed) {
    rng_ = seed ? seed : 0x2545F4914F6CDD1DULL;
    clouds_ = {};
    count_ = 0;
    level_ = 0.f;
    time_ = 0.f;
    engaged_ = false;
}

void ScreenNoiseController::spawn(FogCloud& c, const ScreenNoiseTuning& t, bool anywhere) {
    c = FogCloud{};
    const float lo = std::min(t.diameterMin, t.diameterMax), hi = std::max(t.diameterMin, t.diameterMax);
    const float scale = std::clamp(std::round(rangeF(rng_, lo, hi) / kPuffTexels), 2.f, 6.f);
    c.diameter = scale * kPuffTexels;
    c.x = rangeF(rng_, -0.1f * t.viewWidth, 1.1f * t.viewWidth);
    c.y = rangeF(rng_, -0.1f * t.viewHeight, 1.1f * t.viewHeight);
    const float heading = rangeF(rng_, 0.f, kTwoPi);
    const float speed = t.speed * rangeF(rng_, 0.6f, 1.4f);
    c.vx = std::cos(heading) * speed;
    c.vy = std::sin(heading) * speed;
    c.turn = rangeF(rng_, -0.25f, 0.25f);
    c.life = rangeF(rng_, std::min(t.lifeMin, t.lifeMax), std::max(t.lifeMin, t.lifeMax));
    // The first fill starts mid-life so the clouds do not all peak and fade together.
    c.age = anywhere ? rangeF(rng_, 0.f, c.life * 0.8f) : 0.f;
    c.breathPhase = rangeF(rng_, 0.f, kTwoPi);
    c.breathRate = rangeF(rng_, 0.5f, 1.4f);
    c.huePhase = rangeF(rng_, 0.f, kTwoPi);
    c.puffA = static_cast<int>(randF(rng_) * kPuffVariants) % kPuffVariants;
    c.puffB = (c.puffA + 1 + static_cast<int>(randF(rng_) * (kPuffVariants - 1))) % kPuffVariants;
    c.alive = true;
}

float ScreenNoiseController::coverageBound(float px, float py) const {
    float sum = 0.f;
    for (const FogCloud& c : clouds_)
        if (c.alive)
            sum += c.alpha * weightAt(c, px, py);
    return sum;
}

void ScreenNoiseController::applyCentreGuard(const ScreenNoiseTuning& t) {
    const float cx = t.viewWidth * 0.5f, cy = t.viewHeight * 0.5f;
    const float probes[5][2] = {{cx, cy},
                                {cx - t.safeRadius, cy},
                                {cx + t.safeRadius, cy},
                                {cx, cy - t.safeRadius},
                                {cx, cy + t.safeRadius}};
    const float cap = std::clamp(t.safeCoverage, 0.f, 1.f);
    for (FogCloud& c : clouds_)
        c.alpha = c.alive ? c.baseAlpha : 0.f;
    // Scale the clouds that reach a probe until its combined opacity is within the cap. A few passes,
    // because a cloud touching several probes is scaled once per probe.
    for (int pass = 0; pass < 4; ++pass) {
        bool changed = false;
        for (const auto& pr : probes) {
            float sum = 0.f;
            for (const FogCloud& c : clouds_)
                if (c.alive)
                    sum += c.alpha * weightAt(c, pr[0], pr[1]);
            if (sum <= cap + 1e-4f)
                continue;
            const float k = cap / sum;
            for (FogCloud& c : clouds_) {
                if (!c.alive)
                    continue;
                const float w = weightAt(c, pr[0], pr[1]);
                // a cloud barely reaching the probe is scaled in gradually, so nothing pops
                c.alpha *= 1.f - (1.f - k) * smooth01(w / 0.15f);
            }
            changed = true;
        }
        if (!changed)
            break;
    }
}

void ScreenNoiseController::update(float dt, bool driven, const ScreenNoiseTuning& tuning) {
    if (dt <= 0.f)
        return;
    tuning_ = tuning;
    time_ += dt;

    if (driven) {
        level_ = std::min(1.f, level_ + dt / std::max(0.05f, tuning.blendSeconds));
        if (!engaged_) {
            engaged_ = true;
            count_ = std::clamp(tuning.cloudCount, 0, kMaxFogClouds);
            for (int i = 0; i < count_; ++i)
                spawn(clouds_[i], tuning, true);
        }
    } else {
        engaged_ = false;
        level_ = std::max(0.f, level_ - dt / std::max(0.5f, tuning.decaySeconds));
    }
    if (driven)
        count_ = std::clamp(tuning.cloudCount, 0, kMaxFogClouds);

    const float lv = smooth01(level_);
    const float margin = 0.6f;
    for (int i = 0; i < kMaxFogClouds; ++i) {
        FogCloud& c = clouds_[i];
        if (!c.alive) {
            if (driven && i < count_)
                spawn(c, tuning, false);
            else
                continue;
        }
        c.age += dt;
        // curve the heading a little, and move
        const float cs = std::cos(c.turn * dt), sn = std::sin(c.turn * dt);
        const float nvx = c.vx * cs - c.vy * sn, nvy = c.vx * sn + c.vy * cs;
        c.vx = nvx;
        c.vy = nvy;
        c.x += c.vx * dt;
        c.y += c.vy * dt;
        c.breathPhase += c.breathRate * dt;
        const bool offscreen = c.x < -margin * c.diameter || c.x > tuning.viewWidth + margin * c.diameter ||
                               c.y < -margin * c.diameter || c.y > tuning.viewHeight + margin * c.diameter;
        // Leaving the view, or no longer wanted (the threat dropped): fade out now rather than at the end of life.
        if ((offscreen || i >= count_) && c.life - c.age > kFadeSeconds)
            c.life = c.age + kFadeSeconds;
        if (c.age >= c.life) {
            c.alive = false;
            c.alpha = 0.f;
            continue;
        }
        const float fade = smooth01(c.age / kFadeSeconds) * smooth01((c.life - c.age) / kFadeSeconds);
        const float breath = 0.65f + 0.35f * std::sin(c.breathPhase);
        c.baseAlpha = lv * tuning.alphaMax * fade * breath;
        c.mix = 0.5f + 0.5f * std::sin(c.breathPhase * 0.5f + c.huePhase);
        // 230 +- 70 degrees: green-teal (160) through blue (230) to violet (300), never the reds and
        // oranges reserved for hits and low hull. Each cloud runs its own phase.
        c.hue = 230.f + 70.f * std::sin(time_ * kHueRadiansPerSecond + c.huePhase);
    }
    applyCentreGuard(tuning);
}

ScreenNoiseController& GetScreenNoise() {
    static ScreenNoiseController controller;
    return controller;
}
