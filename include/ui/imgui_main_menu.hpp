#pragma once
#include "components/player_ship.hpp"

#include <string>

// Immediate-mode ImGui main menu.
// Draws inside the ImGui frame already opened each tick (rlImGuiBeginDelta).
class ImGuiMainMenu {
public:
    void setWorld(flecs::world* world) { world_ = world; }
    void show();
    void hide();
    bool isOpen() const { return open_; }
    bool quitRequested() const { return quitRequested_; }
    void updatePlayerInfo(const std::string& username);
    void draw(); // call each frame if open, inside the open ImGui frame

private:
    bool open_ = false;
    bool quitRequested_ = false;
    float appearT_ = 0.f; // fade-in easing clock, reset on show()
    std::string username_ = "Pilot";
    flecs::world* world_ = nullptr;
    PlayerShipId selectedShip_ = PlayerShipId::Vanguard;
};

extern ImGuiMainMenu gImGuiMainMenu;
