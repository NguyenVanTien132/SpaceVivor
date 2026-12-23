#include "input/input_manager.hpp"

#ifdef SPACEVIVOR_DEVTOOL
#include "imgui.h"
#endif

#include <iostream>
#include <cmath>

InputManager gInputManager;

namespace {
const std::vector<FixedInputBinding>& FixedBindings() {
    static const std::vector<FixedInputBinding> bindings = {
        {KEY_W, VirtualAction::MoveUp, "W", "Move Up"},
        {KEY_UP, VirtualAction::MoveUp, "^", "Move Up"},
        {KEY_S, VirtualAction::MoveDown, "S", "Move Down"},
        {KEY_DOWN, VirtualAction::MoveDown, "v", "Move Down"},
        {KEY_A, VirtualAction::MoveLeft, "A", "Move Left"},
        {KEY_LEFT, VirtualAction::MoveLeft, "<-", "Move Left"},
        {KEY_D, VirtualAction::MoveRight, "D", "Move Right"},
        {KEY_RIGHT, VirtualAction::MoveRight, "->", "Move Right"},
        {KEY_SPACE, VirtualAction::Dash, "Space", "Dash"},
        {KEY_E, VirtualAction::Ability, "E", "Active Ability"},
        {KEY_ONE, VirtualAction::SelectCard1, "1", "Select Card 1"},
        {KEY_TWO, VirtualAction::SelectCard2, "2", "Select Card 2"},
        {KEY_THREE, VirtualAction::SelectCard3, "3", "Select Card 3"},
        {KEY_P, VirtualAction::SkipBatch, "P", "Skip Upgrade Batch"},
        {KEY_ESCAPE, VirtualAction::Pause, "Esc", "Pause"},
        {KEY_ESCAPE, VirtualAction::Back, "Esc", "Back"},
        {KEY_ENTER, VirtualAction::Confirm, "Enter", "Confirm"},
        {KEY_R, VirtualAction::Restart, "R", "Restart Run"},
        {KEY_M, VirtualAction::MainMenu, "M", "Main Menu"},
        {KEY_UP, VirtualAction::NavigateUp, "^", "Navigate Up"},
        {KEY_DOWN, VirtualAction::NavigateDown, "v", "Navigate Down"},
        {KEY_LEFT, VirtualAction::NavigateLeft, "<-", "Navigate Left"},
        {KEY_RIGHT, VirtualAction::NavigateRight, "->", "Navigate Right"},
        {KEY_TAB, VirtualAction::NavigateNext, "Tab", "Next Control"},
    };
    return bindings;
}
} // namespace

void InputManager::init() {
    clearFrameState();
    std::cout << "[InputManager] Registered " << FixedBindings().size() << " fixed keyboard bindings\n";
}

void InputManager::clearFrameState() {
    for (int i = 0; i < kActionCount; ++i) {
        pressed_[i] = false;
        held_[i] = false;
    }
}

void InputManager::poll() {
    clearFrameState();
#ifdef SPACEVIVOR_DEVTOOL
    // Ctrl/Shift + number edits weapons and digits typed into a panel field are text:
    // neither may also pick an upgrade card.
    const bool blockCardKeys = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ||
                               IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT) ||
                               (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput);
#endif

    // Action-oriented rows allow one key to have context-specific meanings
    // (ESC = Pause/Back, arrows = movement/UI navigation).
    for (const FixedInputBinding& binding : FixedBindings()) {
        const int idx = static_cast<int>(binding.action);
#ifdef SPACEVIVOR_DEVTOOL
        if (blockCardKeys && binding.action >= VirtualAction::SelectCard1 &&
            binding.action <= VirtualAction::SelectCard3)
            continue;
#endif
        if (IsKeyPressed(binding.key))
            pressed_[idx] = true;
        if (IsKeyDown(binding.key))
            held_[idx] = true;
    }
}

void InputManager::inject(VirtualAction action, bool held, bool pressed) {
    const int idx = static_cast<int>(action);
    if (idx < 0 || idx >= kActionCount)
        return;
    held_[idx] = held_[idx] || held;
    pressed_[idx] = pressed_[idx] || pressed;
}

bool InputManager::isActionPressed(VirtualAction action) const {
    int idx = static_cast<int>(action);
    return (idx >= 0 && idx < kActionCount) ? pressed_[idx] : false;
}

bool InputManager::isActionHeld(VirtualAction action) const {
    int idx = static_cast<int>(action);
    return (idx >= 0 && idx < kActionCount) ? held_[idx] : false;
}

Vector2 InputManager::getMoveVector() const {
    float x = 0.f, y = 0.f;
    if (isActionHeld(VirtualAction::MoveLeft))
        x -= 1.f;
    if (isActionHeld(VirtualAction::MoveRight))
        x += 1.f;
    if (isActionHeld(VirtualAction::MoveUp))
        y -= 1.f;
    if (isActionHeld(VirtualAction::MoveDown))
        y += 1.f;

    // Normalise diagonal movement to prevent faster diagonal speed
    float len = std::sqrt(x * x + y * y);
    if (len > 1.f) {
        x /= len;
        y /= len;
    }

    return {x, y};
}

const std::vector<FixedInputBinding>& InputManager::bindings() const {
    return FixedBindings();
}
