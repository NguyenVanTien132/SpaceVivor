#include "ui/ui_input_router.hpp"
#include "input/input_manager.hpp"

#include "imgui.h"

UIInputRouter gUiInputRouter;

void UIInputRouter::beginFrame() {
    state_ = {};
}

void UIInputRouter::finalize(bool imgui_mouse_capture, bool imgui_keyboard_capture, bool gameplay_active) {
    state_.imguiMouseCaptured = imgui_mouse_capture;
    state_.imguiKeyboardCaptured = imgui_keyboard_capture;
    state_.gameplayMouseAllowed = !imgui_mouse_capture;
    state_.gameplayKeyboardAllowed = !imgui_keyboard_capture;
    state_.debugGameplayInputAllowed = gameplay_active && state_.gameplayMouseAllowed && state_.gameplayKeyboardAllowed;
}

void UIInputRouter::routeVirtualNavigation() const {
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_UpArrow, gInputManager.isActionHeld(VirtualAction::NavigateUp));
    io.AddKeyEvent(ImGuiKey_DownArrow, gInputManager.isActionHeld(VirtualAction::NavigateDown));
    io.AddKeyEvent(ImGuiKey_LeftArrow, gInputManager.isActionHeld(VirtualAction::NavigateLeft));
    io.AddKeyEvent(ImGuiKey_RightArrow, gInputManager.isActionHeld(VirtualAction::NavigateRight));
    io.AddKeyEvent(ImGuiKey_Tab, gInputManager.isActionHeld(VirtualAction::NavigateNext));
    io.AddKeyEvent(ImGuiKey_Enter, gInputManager.isActionHeld(VirtualAction::Confirm));
}
