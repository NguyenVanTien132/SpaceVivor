#include "app/asset_loader.hpp"
#include "render/sprite_renderer.hpp"
#include "render/ui_textures.hpp"
#include "render/background_renderer.hpp"
#include "systems/audio_system.hpp"
#include "systems/music_system.hpp"
#include "ui/game_state.hpp"
#include "ui/imgui_main_menu.hpp"
#include "render/menu_background.hpp"
#include <iostream>
#include <algorithm>

namespace AssetLoader {
enum class Phase { Init, Sprites, Background, UiTextures, Audio, Music, Failed, Complete };

static Phase gPhase = Phase::Init;
static int gCurrentIndex = 0;
static double gStartTime = 0.0;

static const int kTotalSprites = kSpriteTypeCount;
static const int kTotalUiTextures = GetUITextureLoadStepCount();

// For progress bar calculation
static int gLoadedCount = 0;
static const int kTotalAssets = kTotalSprites + 1 + kTotalUiTextures + 1 + 1;

static std::string gStatusText = "Initializing...";

void Initialize(flecs::world& world) {
    gPhase = Phase::Init;
    gCurrentIndex = 0;
    gLoadedCount = 0;
    gStartTime = GetTime();
    gStatusText = "Starting asset loader...";
}

bool Tick(flecs::world& world) {
    switch (gPhase) {
    case Phase::Init: {
        gPhase = Phase::Sprites;
        gCurrentIndex = 0;
        gStatusText = "Loading sprite textures...";
        return false;
    }
    case Phase::Sprites: {
        // Load 3 sprites per frame to keep smooth 60fps splash screen
        for (int i = 0; i < 3; ++i) {
            if (gCurrentIndex < kTotalSprites) {
                if (!LoadSpriteTextureStep(gCurrentIndex)) {
                    gStatusText = "ERROR: required sprite could not be loaded.";
                    std::cerr << "[AssetLoader] FATAL: aborting startup because a required sprite failed to load.\n";
                    gPhase = Phase::Failed;
                    return false;
                }
                gCurrentIndex++;
                gLoadedCount++;
            }
        }
        gStatusText = "Loading sprites (" + std::to_string(gCurrentIndex) + "/" + std::to_string(kTotalSprites) + ")";
        if (gCurrentIndex >= kTotalSprites) {
            gPhase = Phase::Background;
            gCurrentIndex = 0;
        }
        return false;
    }
    case Phase::Background: {
        gStatusText = "Loading environment background...";
        LoadBackground();
        gLoadedCount++;
        gPhase = Phase::UiTextures;
        gCurrentIndex = 0;
        return false;
    }
    case Phase::UiTextures: {
        // Load 3 UI textures per frame
        for (int i = 0; i < 3; ++i) {
            if (gCurrentIndex < kTotalUiTextures) {
                if (!LoadUITextureStep(gCurrentIndex)) {
                    gStatusText = "ERROR: required interface art could not be loaded.";
                    std::cerr << "[AssetLoader] FATAL: missing required interface art.\n";
                    gPhase = Phase::Failed;
                    return false;
                }
                gCurrentIndex++;
                gLoadedCount++;
            }
        }
        gStatusText =
            "Loading interface assets (" + std::to_string(gCurrentIndex) + "/" + std::to_string(kTotalUiTextures) + ")";
        if (gCurrentIndex >= kTotalUiTextures) {
            gPhase = Phase::Audio;
            gCurrentIndex = 0;
        }
        return false;
    }
    case Phase::Audio: {
        gStatusText = "Loading audio events...";
        LoadAudioResources(world);
        LoadAudioSettings(); // restore master/sfx volumes
        gLoadedCount++;
        gPhase = Phase::Music;
        return false;
    }
    case Phase::Music: {
        gStatusText = "Loading background music streams...";
        LoadMusicResources();
        SetDesiredMusicTrack(MusicTrack::Menu); // Main menu music
        gLoadedCount++;
        gPhase = Phase::Complete;
        return false;
    }
    case Phase::Failed:
        return false;
    case Phase::Complete: {
        gStatusText = "Finalizing startup setup...";
        gImGuiMainMenu.show();
        gGameState.setState(GameState::MainMenu);
        double elapsed = GetTime() - gStartTime;
        std::cout << "[AssetLoader] Startup assets successfully loaded!\n";
        std::cout << "[AssetLoader] Total Startup Time (including Splash Screen): " << elapsed << " seconds.\n";
        return true;
    }
    }
    return false;
}

bool HasFailed() {
    return gPhase == Phase::Failed;
}

float GetProgress() {
    return std::clamp(static_cast<float>(gLoadedCount) / kTotalAssets, 0.0f, 1.0f);
}

} // namespace AssetLoader
