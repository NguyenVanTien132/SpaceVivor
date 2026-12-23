#pragma once

#include <cstdint>

// All game interactions as semantic labels.
enum class VirtualAction : uint32_t {
    MoveUp,
    MoveDown,
    MoveLeft,
    MoveRight,
    Dash,
    SelectCard1,
    SelectCard2,
    SelectCard3,
    SkipBatch,
    Pause,
    Back,
    Confirm,
    Restart,
    MainMenu,
    NavigateUp,
    NavigateDown,
    NavigateLeft,
    NavigateRight,
    NavigateNext,
    Ability,
    COUNT
};
