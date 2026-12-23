#pragma once
#include "flecs.h"
#include <string>
#include <vector>

// Immediate-mode ImGui weapons arsenal.
class ImGuiWeaponsArsenal {
public:
    void setWorld(flecs::world* world) { world_ = world; }
    void show();
    void hide();
    bool isOpen() const { return open_; }
    void draw();

private:
    void refreshMeta();
    void onUnlockClick(const std::string& weaponKey);

    flecs::world* world_ = nullptr;
    bool open_ = false;
    int cachedEc_ = 0;
    int selectedWeaponId_ = -1;
    bool ultimate_ = false;
    std::vector<std::string> cachedUnlocked_;
    std::string errorMsg_;
};

extern ImGuiWeaponsArsenal gImGuiWeaponsArsenal;
