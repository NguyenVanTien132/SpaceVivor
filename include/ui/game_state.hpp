#pragma once

#include <cstddef>
#include <vector>

// Game state machine for menu navigation and game flow control.
// Manages transitions between Splash, MainMenu, InGame, Paused, ResultScreen, etc.
enum class GameState { Startup, MainMenu, InGame, Paused, ResultScreen };

// Upgrade-card selection already freezes gameplay, so it cannot transition
// into the separate pause menu state. After the lethal hit the pause fade would
// overwrite the death fade-to-black and the result screen would never open.
constexpr bool CanEnterPauseFromGameplay(bool upgradeHUDActive, bool playerDeathPending) {
    return !upgradeHUDActive && !playerDeathPending;
}

class GameStateManager {
public:
    void setState(GameState newState);
    GameState getState() const { return currentState_; }

    bool isGameplayActive() const {
        return currentState_ == GameState::InGame || currentState_ == GameState::ResultScreen;
    }

private:
    GameState currentState_ = GameState::Startup;
};

extern GameStateManager gGameState;
