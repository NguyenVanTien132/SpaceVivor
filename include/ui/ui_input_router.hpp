#pragma once

class UIInputRouter {
public:
    struct State {
        bool imguiMouseCaptured = false;
        bool imguiKeyboardCaptured = false;
        bool gameplayMouseAllowed = true;
        bool gameplayKeyboardAllowed = true;
        bool debugGameplayInputAllowed = true;
    };

    void beginFrame();
    void finalize(bool imgui_mouse_capture, bool imgui_keyboard_capture, bool gameplay_active);
    void routeVirtualNavigation() const;

    bool gameplayKeyboardAllowed() const { return state_.gameplayKeyboardAllowed; }
    bool debugGameplayInputAllowed() const { return state_.debugGameplayInputAllowed; }
    const State& state() const { return state_; }

private:
    State state_{};
};

extern UIInputRouter gUiInputRouter;
