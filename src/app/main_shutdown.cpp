#include "main_shutdown.hpp"

#include "app_context.hpp"
#include "main_rewards.hpp"
#include "render/camera_state.hpp"
#include "render/render_helpers.hpp"
#include "render/sprite_renderer.hpp"
#include "render/background_renderer.hpp"
#include "render/ui_textures.hpp"
#include "render/visual_style.hpp"
#include "systems/audio_system.hpp"
#include "systems/music_system.hpp"
#include "systems/debug_system.hpp"
#include "ui/raylib_hud.hpp"
#include "ui/imgui_upgrade_cards.hpp"

#include "raylib.h"
#include "rlImGui.h"

void DoShutdown(AppContext& app) {
    flushPendingPostMatchReward(app.world);
    ShutdownDebugOverlay();
    gRaylibHud.setWorld(nullptr);
    gImGuiUpgradeCards.setWorld(nullptr);

    // RunStartup can fail before InitWindow() (e.g. a required data/ file is
    // missing), and main() still calls DoShutdown on that path. Everything below
    // needs a live window / GL context; CloseWindow() in particular dereferences
    // a NULL platform handle when the window was never created.
    if (!IsWindowReady())
        return;

    UnloadSpriteTextures();
    UnloadBackground();
    visual::UnloadFonts();
    UnloadRaylibHud();
    UnloadUITextures();
    rlImGuiShutdown();
    DestroyCameraState();
    UnloadAudioResources(); // free LoadSound() buffers before closing device
    UnloadMusicResources(); // free music streams before closing device
    CloseAudioDevice();
    CloseWindow();
}
