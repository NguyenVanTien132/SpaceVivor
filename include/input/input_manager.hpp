#pragma once

#include "input/input_action.hpp"
#include "raylib.h"

#include <cstdint>
#include <vector>

struct FixedInputBinding {
    int key = KEY_NULL;
    VirtualAction action = VirtualAction::COUNT;
    const char* keyLabel = "";
    const char* actionLabel = "";
};

// Central keyboard manager. Bindings are fixed in code by design: Settings may
// display them, but neither JSON nor runtime UI can change them.
class InputManager {
public:
    void init();
    void poll();
    void clearFrameState();
    // Dev autoplay: OR synthetic state into the frame after poll().
    void inject(VirtualAction action, bool held, bool pressed);

    bool isActionPressed(VirtualAction action) const;
    bool isActionHeld(VirtualAction action) const;
    Vector2 getMoveVector() const;
    const std::vector<FixedInputBinding>& bindings() const;

private:
    static constexpr int kActionCount = static_cast<int>(VirtualAction::COUNT);

    bool held_[kActionCount] = {};
    bool pressed_[kActionCount] = {};
};

extern InputManager gInputManager;
