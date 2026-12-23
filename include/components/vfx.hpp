#pragma once

#include <cstdint>
#include <algorithm>

// Enemy sprite flash on hit.
struct FlashComponent {
    float timer = 0.f;
    float duration = 0.1f;
    uint8_t r = 255, g = 60, b = 60;
};

// Floating damage number entity.
struct DamageTextData {
    float amount = 0.f;
    float vx = 0.f;
    float vy = 0.f;
    float lifetime = 0.5f;
    float maxLifetime = 0.5f;
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    float scale = 1.f; // peak render scale; crits spawn > 1 and ease back to 1
    bool crit = false; // drives pop easing at render time
};

// Keep room for the player's damage and critical hits during dense AOE bursts.
inline bool HasDamageTextBudget(int available, bool critical, bool playerHit) {
    return available > ((critical || playerHit) ? 0 : 16);
}

// Transient event feedback: authored physical burst or explicit energy pulse.
struct ExplosionFx {
    float radius = 0.f;
    float maxRadius = 40.f;
    float age = 0.f;
    float life = 0.4f;
    uint8_t r = 255, g = 140, b = 40;
    // Presentation intent is explicit; color changes must not change the effect type.
    bool energyPulse = false;
};

// Frame freeze on player lethal hit.
struct HitStopState {
    float timer = 0.f;
    void trigger(float dur) { timer = std::max(timer, dur); }
};

// Camera shake on player damage and boss death.
struct ScreenShakeState {
    float amplitude = 0.f;
    float timer = 0.f;
    float duration = 0.f; // original timer value, for decay ratio
    void trigger(float amp, float dur) {
        if (amp > amplitude)
            amplitude = amp;
        if (dur > timer) {
            timer = dur;
            duration = dur;
        }
    }
};

// Screen-space color-coded edge flash when the player takes contact damage.
struct PlayerHitFlashState {
    float timer = 0.f;
    float duration = 0.3f;
    void trigger() { timer = duration; }
};

// Short glow around the player after receiving a benefit (heal, magnet, weapon, level-up).
struct PlayerBuffGlowState {
    float timer = 0.f;
    float duration = 0.9f;
    uint8_t r = 255, g = 255, b = 255;
    void trigger(uint8_t cr, uint8_t cg, uint8_t cb) {
        timer = duration;
        r = cr;
        g = cg;
        b = cb;
    }
};

extern HitStopState gHitStop;
extern ScreenShakeState gScreenShake;
extern PlayerHitFlashState gPlayerHitFlash;
extern PlayerBuffGlowState gPlayerBuffGlow;

// Pulsing color-coded vignette before the boss appears.
struct BossIncomingState {
    float timer = 0.f;
    float duration = 0.f;
    bool active = false;
    void trigger(float dur) {
        if (!active) {
            timer = dur;
            duration = dur;
            active = true;
        }
    }
    void dismiss() {
        active = false;
        timer = 0.f;
    }
};
extern BossIncomingState gBossIncoming;
