#include "render/hull_overlay.hpp"
#include "render/sprite_renderer.hpp"
#include "render/render_helpers.hpp"
#include "systems/ability_effects.hpp"
#include "components/gameplay.hpp"
#include "components/hazards.hpp"
#include "components/special_enemies.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include <algorithm>
#include <cmath>

namespace {
Color Tone(uint8_t r, uint8_t g, uint8_t b, float strength) {
    return {r, g, b, static_cast<uint8_t>(std::clamp(strength, 0.f, 1.f) * 255.f)};
}

// Blink that speeds up as the attack nears, so the cue reads as a countdown.
float WindupStrength(float charge) {
    const float blink = .5f + .5f * std::sin(WorldVisualTime() * (charge > .7f ? 20.f : 12.f));
    return (.25f + .45f * charge) * (.55f + .45f * blink);
}
} // namespace

Color HullOverlay(flecs::entity e) {
    if (const auto* flash = e.try_get<FlashComponent>(); flash && flash->timer > 0 && flash->duration > 0) {
        const float hit = std::clamp(flash->timer / flash->duration, 0.f, 1.f);
        return e.has<PlayerTag>() ? Tone(255, 85, 55, hit * .8f) : Tone(255, 240, 187, hit * .9f);
    }
    if (const auto* ai = e.try_get<AIState>(); ai && ai->telegraphTimer > 0) {
        const float charge = 1.f - std::clamp(ai->telegraphTimer / std::max(.01f, ai->fireTelegraphTime), 0.f, 1.f);
        return Tone(255, 200, 90, WindupStrength(charge));
    }
    if (const auto* s = e.try_get<SpecialEnemyState>(); s && (s->armed || s->winding)) {
        const float charge = 1.f - std::clamp(s->timer / std::max(.01f, s->tuning.windup), 0.f, 1.f);
        return s->armed ? Tone(255, 100, 70, WindupStrength(charge)) : Tone(255, 200, 90, WindupStrength(charge));
    }
    if (IsFrozenFor(e))
        return Tone(120, 200, 255, .55f);
    if (!e.has<PlayerTag>() && IsSuppressedFor(e))
        return Tone(255, 160, 70, .45f);
    if (const auto* slow = e.try_get<HazardSlowEffect>(); slow && slow->remainingSeconds > 0.f)
        return Tone(110, 190, 255, .40f);
    if (const auto* cooldown = e.try_get<CooldownSlowEffect>(); cooldown && cooldown->remainingSeconds > 0.f)
        return Tone(150, 230, 100, .45f);
    if (const auto* mutation = e.try_get<EnemyMutationState>(); mutation && mutation->appliedMutations > 0)
        return mutation->hasRanged ? Tone(234, 133, 255, .22f) : Tone(102, 233, 248, .22f);
    return {0, 0, 0, 0};
}

void DrawPlayerAura(flecs::entity player, Vector2 center, float) {
    const auto world = player.world();
    const auto draw = [&](Texture2D texture, uint8_t alpha = 255) {
        DrawHullSprite(texture, center, 1.f, 0.f, {255, 255, 255, alpha});
    };
    static Texture2D overclock{}, freeze{}, dash{}, buff{};
    if (!overclock.id) {
        overclock = GetPixelVfx("vfx_aura_overclock");
        freeze = GetPixelVfx("vfx_aura_freeze");
        dash = GetPixelVfx("vfx_aura_dash");
        buff = GetPixelVfx("vfx_pickup_glow_gold");
    }
    if (OverclockHaste(world) > 1.f)
        draw(overclock);
    if (IsTimeFrozen(world))
        draw(freeze);
    if (const auto* d = player.try_get<DashState>(); d && d->iframeActive)
        draw(dash);
    if (gPlayerBuffGlow.timer > 0.f && gPlayerBuffGlow.duration > 0.f)
        draw(buff, static_cast<uint8_t>(255.f * gPlayerBuffGlow.timer / gPlayerBuffGlow.duration));
}
