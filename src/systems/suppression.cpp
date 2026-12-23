#include "systems/suppression.hpp"

#include "components/boss_abilities.hpp"
#include "components/gameplay.hpp"
#include "components/tags.hpp"
#include "core/xorshift64.hpp"
#include "systems/enemy_ai_system.hpp"
#include "systems/special_enemy_system.hpp"

void BeginSuppression(flecs::world& world, float graceMin, float graceMax) {
    static uint64_t rng = 0x5EEDC0DE12345ULL;
    auto grace = [&] {
        return graceMin + (graceMax - graceMin) * randF(rng);
    };

    world.query_builder<>().with<EnemyTag>().with<ActiveTag>().build().each([&](flecs::entity e) {
        if (AIState* ai = e.try_get_mut<AIState>()) {
            if (ai->telegraphTimer > 0.f)
                ClearRangedTelegraph(e, *ai);
            if (ai->fireCooldown > 0.f)
                ai->fireTimer += grace();
        }
        SuppressSpecialEnemy(e);
        if (BossAbilitySet* boss = e.try_get_mut<BossAbilitySet>()) {
            boss->isCharging = false;
            boss->chargeTimer = 0.f;
            boss->castGap += grace();
        }
    });
}
