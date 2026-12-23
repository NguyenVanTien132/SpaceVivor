#pragma once
#include "components/meta_progression.hpp"
#include "flecs.h"
#include <string>

// Immediate-mode ImGui tech tree.
class ImGuiTechTree {
public:
    void setWorld(flecs::world* world) { world_ = world; }
    void show();
    void hide();
    bool isOpen() const { return open_; }
    void draw();

private:
    void snapshotMeta();
    void onBuyClick(int i);
    void onRespecClick();
    void mapError(const std::string& err);

    flecs::world* world_ = nullptr;
    bool open_ = false;
    bool hasMeta_ = false;
    std::string purchaseError_;
    MetaProgressionData cachedMeta_;
    int selectedBranch_ = 0;
};

extern ImGuiTechTree gImGuiTechTree;
