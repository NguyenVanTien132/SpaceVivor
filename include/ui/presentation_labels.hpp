#pragma once

#include <cctype>
#include <string>

// Player-facing vocabulary only. Registry keys and saved weapon IDs stay stable.
inline std::string WeaponDisplayName(const std::string& name) {
    if (name == "seed_gun")
        return "Fragment Emitter";
    if (name == "seed_gun_ultimate")
        return "Fragment Emitter Ultimate";
    if (name == "decoy_gun")
        return "Decoy Launcher";
    if (name == "decoy_gun_ultimate")
        return "Decoy Launcher Ultimate";
    if (name == "blackhole_gun")
        return "Singularity Launcher";
    if (name == "blackhole_gun_ultimate")
        return "Singularity Launcher Ultimate";
    if (name == "bomb_gun")
        return "Bomb Launcher";
    if (name == "bomb_gun_ultimate")
        return "Bomb Launcher Ultimate";
    std::string label;
    label.reserve(name.size());
    bool capitalize = true;
    for (unsigned char ch : name) {
        if (ch == '_' || ch == '-') {
            label.push_back(' ');
            capitalize = true;
        } else {
            label.push_back(static_cast<char>(capitalize ? std::toupper(ch) : std::tolower(ch)));
            capitalize = std::isspace(ch) != 0;
        }
    }
    return label;
}
