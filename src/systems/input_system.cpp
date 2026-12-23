#include "systems/input_system.hpp"
#include "core/ecs_world.hpp"
#include "input/input_manager.hpp"
#include "input/input_action.hpp"
#include "data/data_registry.hpp"
#include "components/input.hpp"
#include "components/combat.hpp"
#include "components/tags.hpp"
#include "ui/ui_input_router.hpp"

void RegisterInputSystem(flecs::world& world) {
    world.system<InputComponent>().with<PlayerTag>().kind(PhaseInput).each([](flecs::entity e, InputComponent& inp) {
        // Disable player inputs immediately if player is dead
        if (const HPComponent* hp = e.try_get<HPComponent>()) {
            if (hp->current <= 0.f) {
                inp.moveX = 0.f;
                inp.moveY = 0.f;
                inp.dashPressed = false;
                inp.dashBufferTimer = 0.f;
                inp.selectCard1 = false;
                inp.selectCard2 = false;
                inp.selectCard3 = false;
                inp.cycleFocus = false;
                inp.confirmCard = false;
                inp.skipBatch = false;
                inp.abilityPressed = false;
                return;
            }
        }

        if (gUiInputRouter.gameplayKeyboardAllowed()) {
            float dt = e.world().delta_time();
            if (inp.dashBufferTimer > 0.f) {
                inp.dashBufferTimer -= dt;
                if (inp.dashBufferTimer < 0.f)
                    inp.dashBufferTimer = 0.f;
            }

            if (gInputManager.isActionPressed(VirtualAction::Dash)) {
                inp.dashBufferTimer = gDataRegistry.getPlayer().dashBufferWindow;
                inp.dashPressed = true;
            } else {
                inp.dashPressed = false;
            }

            inp.abilityPressed = gInputManager.isActionPressed(VirtualAction::Ability);

            const Vector2 mv = gInputManager.getMoveVector();
            inp.moveX = mv.x;
            inp.moveY = mv.y;
        } else {
            inp.moveX = 0.f;
            inp.moveY = 0.f;
            inp.dashPressed = false;
            inp.dashBufferTimer = 0.f;
            inp.abilityPressed = false;
        }

        // Upgrade-card actions remain available while the modal captures
        // keyboard input; its system ignores them when no batch is open.
        inp.selectCard1 = gInputManager.isActionPressed(VirtualAction::SelectCard1);
        inp.selectCard2 = gInputManager.isActionPressed(VirtualAction::SelectCard2);
        inp.selectCard3 = gInputManager.isActionPressed(VirtualAction::SelectCard3);
        inp.cycleFocus = gInputManager.isActionPressed(VirtualAction::NavigateNext);
        inp.confirmCard = gInputManager.isActionPressed(VirtualAction::Confirm);
        inp.skipBatch = gInputManager.isActionPressed(VirtualAction::SkipBatch);
    });
}
