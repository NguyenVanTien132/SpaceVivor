#include "systems/audio_system.hpp"
#include "ui/game_state.hpp"
#include "render/screen_fade.hpp"
#ifdef _DEBUG
#include <iostream>
#endif

GameStateManager gGameState;

void GameStateManager::setState(GameState newState) {
    if (currentState_ == newState)
        return;
    TriggerScreenFade(); // fade-from-black on every scene change
#ifdef _DEBUG
    GameState from = currentState_;
#endif
    if (newState == GameState::Paused)
        PlayInterfaceSound(SoundID::kPause);
    else if (currentState_ == GameState::Paused && newState == GameState::InGame)
        PlayInterfaceSound(SoundID::kResume);
    else if (newState == GameState::MainMenu && currentState_ != GameState::Startup)
        PlayInterfaceSound(SoundID::kUiBack);
    currentState_ = newState;
#ifdef _DEBUG
    const char* stateNames[] = {"Startup", "MainMenu", "InGame", "Paused", "ResultScreen"};
    constexpr int kNameCount = sizeof(stateNames) / sizeof(stateNames[0]);
    static_assert(kNameCount == static_cast<int>(GameState::ResultScreen) + 1,
                  "stateNames must cover every GameState enumerator");
    auto name = [&](GameState s) {
        int i = (int)s;
        return (i >= 0 && i < kNameCount) ? stateNames[i] : "?";
    };
    std::cout << "[GameState] " << name(from) << " -> " << name(currentState_) << std::endl;
#endif
}
