#include "render/visual_style.hpp"
#include "app_context.hpp"
#include "main_loop.hpp"
#include "app/asset_loader.hpp"
#include "app/embedded_assets.hpp"
#include "dev_capture.hpp"
#include "dev_autoplay.hpp"

#include <chrono>
#include <cmath>

#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"

#include "main_reset.hpp"
#include "main_rewards.hpp"
#include "main_shutdown.hpp"
#include "components/gameplay.hpp"
#include "components/tags.hpp"
#include "components/vfx.hpp"
#include "core/frame_stats.hpp"
#include "core/game_runtime.hpp"
#include "core/spatial_hash.hpp"
#include "data/data_registry.hpp"
#include "data/file_watcher.hpp"
#include "input/input_manager.hpp"
#include "render/camera_state.hpp"
#include "render/menu_background.hpp"
#include "render/render_helpers.hpp"
#include "render/screen_fade.hpp"
#include "systems/music_system.hpp"
#include "systems/audio_system.hpp"
#include "systems/debug_system.hpp"
#include "ui/imgui_credits.hpp"
#include "ui/game_state.hpp"
#include "ui/raylib_hud.hpp"
#include "ui/imgui_main_menu.hpp"
#include "ui/imgui_pause_menu.hpp"
#include "ui/imgui_result_screen.hpp"
#include "ui/imgui_settings.hpp"
#include "ui/imgui_tech_tree.hpp"
#include "ui/ui_input_router.hpp"
#include "ui/imgui_upgrade_cards.hpp"
#include "ui/imgui_weapons_arsenal.hpp"
#include "systems/upgrade_hud_system.hpp"
#include "core/display_settings.hpp"
#include "ui/imgui_theme.hpp"
#include "render/ui_layout.hpp"

namespace {
bool EndsWith(const std::string& value, const char* suffix) {
    const size_t suffixLen = std::char_traits<char>::length(suffix);
    return value.size() >= suffixLen && value.compare(value.size() - suffixLen, suffixLen, suffix) == 0;
}

void TickEndOfFrame(const PriorityIndicatorQueries& priorityQueries) {
    rlImGuiEnd();
    // Fade overlay drawn after ImGui so it covers menus too, before the frame
    // is presented. Advance then draw so a freshly-triggered fade shows at full
    // black on its first frame.
    UpdateScreenFade(GetFrameTime());
    DrawScreenFade(GetScreenWidth(), GetScreenHeight());
    if (gGameState.getState() == GameState::InGame)
        DrawPriorityIndicators(priorityQueries);
    DevCaptureBeforePresent();
    EndDrawing();
}

void UpdateFrameUi() {
    gImGuiUpgradeCards.update();
    gRaylibHud.update();
    const bool childWasOpen =
        gImGuiCredits.isOpen() || gImGuiSettings.isOpen() || gImGuiWeaponsArsenal.isOpen() || gImGuiTechTree.isOpen();
    gImGuiCredits.draw();
    if (gImGuiSettings.isOpen())
        gImGuiSettings.draw();
    else
        gImGuiSettings.tickClosed();
    gImGuiWeaponsArsenal.draw();
    gImGuiTechTree.draw();
    // Opening takes effect next frame. Closing never submits parent controls
    // under the release of the same mouse gesture.
    if (!childWasOpen) {
        if (gGameState.getState() == GameState::Paused)
            gImGuiPauseMenu.draw();
        gImGuiMainMenu.draw();
    }
}

// Pick the background track from game state: menu screens use the menu track,
// active gameplay uses the gameplay track, and gameplay with a live boss on the
// field swaps to the boss track. Pause and the result screen ask for no track,
// so the current one fades out and its stream stops.
//
// qBoss is owned by RunMainLoop rather than being a function-local static: a
// static flecs::query outlives the world (AppContext is a local in main()), so
// its destructor would run during static destruction and call ecs_query_fini()
// on an already-torn-down allocator.
void UpdateMusicForState(const flecs::query<>& qBoss) {
    const GameState state = gGameState.getState();
    if (state == GameState::MainMenu) {
        SetDesiredMusicTrack(MusicTrack::Menu);
    } else if (state == GameState::Paused || state == GameState::ResultScreen) {
        SetDesiredMusicTrack(MusicTrack::None);
    } else if (gGameState.isGameplayActive()) {
        const bool bossAlive = qBoss.count() > 0;
        SetDesiredMusicTrack(bossAlive ? MusicTrack::Boss : MusicTrack::Gameplay);
    }
    UpdateMusic(GetFrameTime());
}

void EnsureMainMenuOpen() {
    if (!gImGuiMainMenu.isOpen())
        gImGuiMainMenu.show();
}

void UpdateMainMenuPlayerInfo() {
    gImGuiMainMenu.updatePlayerInfo("Pilot");
}

void TickPausedState() {
    if (gCameraState.initialized) {
        PresentRenderTarget(gCameraState.baseWidth, gCameraState.baseHeight);
    }
    // The UI dispatcher submits the pause window after checking child routes.
}

void HandleResultScreenTail(flecs::world& world, const flecs::query<ResultScreenState>& qResultScreen) {
    bool restart = false, mainMenu = false;
    qResultScreen.each([&](ResultScreenState& rs) {
        if (rs.active && gGameState.getState() == GameState::InGame) {
            gGameState.setState(GameState::ResultScreen);
        }
        if (rs.restartRequested) {
            rs.restartRequested = false;
            restart = true;
        }
        if (rs.mainMenuRequested) {
            rs.mainMenuRequested = false;
            mainMenu = true;
        }
    });
    // The reset strips components from the player entity, so it must run after the
    // query iteration: the player's table is locked while qResultScreen iterates it.
    if (restart) {
        ResetGameForNewRun(world);
        gGameState.setState(GameState::InGame);
    }
    if (mainMenu) {
        ResetGameForNewRun(world);
        gGameState.setState(GameState::MainMenu);
        gImGuiMainMenu.show();
    }
    gImGuiResultScreen.update();
}

void TickGameplayWorld(flecs::world& world, const flecs::query<ResultScreenState>& qResultScreen) {
    using clock = std::chrono::high_resolution_clock;
    const auto t0 = clock::now();
    const int clientWidth = GetScreenWidth();
    const int clientHeight = GetScreenHeight();
    if (clientWidth > 0 && clientHeight > 0) {
        const bool expandWidth = IsWindowState(FLAG_WINDOW_RESIZABLE) && IsWindowMaximized() &&
                                 !IsWindowFullscreen() && !IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);
        ResizeCameraTargets(CameraRenderWidth(clientWidth, clientHeight, gCameraState.configuredWidth,
                                              gCameraState.baseHeight, expandWidth));
    }
    // Cap dt at 50ms (20fps minimum) to prevent physics tunneling on frame spikes
    const float dt = std::min(GetFrameTime(), kMaxFrameStepSeconds);

    bool resultScreenFrozen = false;
    qResultScreen.each([dt, &resultScreenFrozen](ResultScreenState& rs) {
        if (rs.triggered && !rs.active) {
            rs.postDeathTimer += dt;
            const auto& vfx = gDataRegistry.getVFX();
            if (!rs.transitionStarted && rs.postDeathTimer >= vfx.playerDeathDriftDuration) {
                TriggerScreenFadeToBlack(vfx.playerDeathFadeDuration);
                rs.transitionStarted = true;
            }
            if (rs.transitionStarted && IsScreenFadeOpaque()) {
                rs.active = true;
            }
        }
        if (rs.active)
            resultScreenFrozen = true;
    });

    int steps = DevAutoplaySteps();
    if (gHitStop.timer > 0.f || gUpgradeHUDIsActive || resultScreenFrozen) {
        gHitStop.timer -= dt;
        if (gHitStop.timer < 0.f)
            gHitStop.timer = 0.f;
        world.set_time_scale(0.f);
    } else {
        world.set_time_scale(1.f);
#ifdef SPACEVIVOR_DEVTOOL
        // Whole steps at the normal dt: one large dt lets fast entities pass through each other.
        steps *= static_cast<int>(GetDebugTimeScale());
#endif
    }
    for (int step = 0; step < steps; ++step) {
        world.progress(dt);
#ifdef SPACEVIVOR_DEVTOOL
        // A level-up or hit-stop raised mid-warp freezes the world on that step.
        if (steps > 1 && (gHitStop.timer > 0.f || gUpgradeHUDIsActive))
            break;
#endif
    }
    const auto t1 = clock::now();
    gFrameStats.ecsTimeMs = std::chrono::duration<float, std::milli>(t1 - t0).count();
}

void DrawSplashScreen() {
    const UiLayout layout = UiLayout::FromClientSize(GetScreenWidth(), GetScreenHeight());
    const float scale = layout.scale;
    const Vector2 center = layout.center();
    ClearBackground(visual::Ink);
    DrawMenuBackground(GetFrameTime());
    const float titleSize = 64 * scale;
    visual::Text("SPACEVIVOR", center.x - visual::TextWidth("SPACEVIVOR", titleSize) * .5f, center.y - 112 * scale,
                 titleSize);
    const char* subtitle = "Preparing flight systems";
    const float body = std::max(15.f, 20 * scale);
    visual::Text(subtitle, center.x - visual::TextWidth(subtitle, body) * .5f, center.y - 24 * scale, body,
                 visual::Muted);
    const float width = 400 * scale, barY = center.y + 35 * scale;
    const float progress = std::clamp(AssetLoader::GetProgress(), 0.f, 1.f);
    DrawRectangleRec({center.x - width * .5f, barY, width, 5 * scale}, {39, 55, 66, 255});
    DrawRectangleRec({center.x - width * .5f, barY, width * progress, 5 * scale}, visual::Orange);
    const char* percent = TextFormat("%d%%", (int)(progress * 100));
    visual::Text(percent, center.x - visual::TextWidth(percent, body) * .5f, barY + 18 * scale, body, visual::Paper);
}

} // namespace

int RunMainLoop(AppContext& app) {
    // Built once here (not as a function-local static) so the query is destroyed
    // while the world is still alive. See UpdateMusicForState.
    const flecs::query<> qBoss = app.world.query_builder<>().with<BossTag>().with<ActiveTag>().build();
    const flecs::query<ResultScreenState> qResultScreen =
        app.world.query_builder<ResultScreenState>().with<PlayerTag>().build();
    const PriorityIndicatorQueries priorityQueries = BuildPriorityIndicatorQueries(app.world);

    int exitCode = 0;
    while (!WindowShouldClose() && !gImGuiMainMenu.quitRequested() && !DevAutoplayWantsQuit()) {
        DevCaptureFrameStart();
        ApplyPendingDisplayMode();
#ifdef SPACEVIVOR_DEVTOOL
        auto changed = gFileWatcher.tick(GetFrameTime());
        if (!changed.empty()) {
            bool reloadData = false;
            for (const auto& path : changed) {
                if (EndsWith(path, ".json"))
                    reloadData = true;
            }
            if (reloadData) {
                const GameRuntime runtime = GetGameRuntime();
                runtime.data->loadAll("data/");
                runtime.spatial->reset(runtime.data->getPhysics().spatialHashCellSize);
            }
        }
#endif

        BeginDrawing();
        ClearBackground(BLACK);

        if (gGameState.getState() == GameState::Startup) {
            AssetLoader::Tick(app.world);
            if (AssetLoader::HasFailed()) {
                EndDrawing();
                exitCode = 1;
                break;
            }
            DrawSplashScreen();
            EndDrawing();
            continue;
        }

        // Animated backdrop behind menu screens (main menu + its sub-screens,
        // which keep the MainMenu state). Drawn before the ImGui frame so menus
        // sit on top.
        if (gGameState.getState() == GameState::MainMenu)
            DrawMenuBackground(GetFrameTime());

        GetGameRuntime().input->poll();
        DevAutoplayTick(app.world);
        gUiInputRouter.routeVirtualNavigation();
        rlImGuiBeginDelta(GetFrameTime());
        UpdateImGuiLayout();
        ImGuiIO& io = ImGui::GetIO();

        gUiInputRouter.beginFrame();
        const bool allowGameplayThroughDevTool =
            IsDebugOverlayVisible() && gGameState.isGameplayActive() && !io.WantTextInput;
        gUiInputRouter.finalize(io.WantCaptureMouse && !allowGameplayThroughDevTool,
                                io.WantCaptureKeyboard && !allowGameplayThroughDevTool, gGameState.isGameplayActive());

        if (gGameState.getState() == GameState::MainMenu) {
            EnsureMainMenuOpen();
            UpdateMainMenuPlayerInfo();
        } else if (gGameState.getState() == GameState::Paused) {
            TickPausedState();
        } else if (gGameState.isGameplayActive()) {
            // Auto-pause on focus loss before ticking gameplay, but not on the result screen
            // where the pause menu is unavailable. A minimized window never reaches this line:
            // raylib blocks the main loop until the window is restored, and by then it has
            // focus again, so the run resumes unpaused. IsWindowMinimized() is kept as a guard.
            bool playerDeathPending = false;
            qResultScreen.each([&playerDeathPending](ResultScreenState& rs) { playerDeathPending |= rs.triggered; });
            if (!DevAutoplayActive() && (IsWindowMinimized() || !IsWindowFocused()) && gGameState.getState() == GameState::InGame &&
                CanEnterPauseFromGameplay(gUpgradeHUDIsActive, playerDeathPending)) {
                gGameState.setState(GameState::Paused);
                gImGuiPauseMenu.show();
            }

            if (gInputManager.isActionPressed(VirtualAction::Pause) && gUiInputRouter.gameplayKeyboardAllowed() &&
                gGameState.getState() == GameState::InGame &&
                CanEnterPauseFromGameplay(gUpgradeHUDIsActive, playerDeathPending) &&
                !gImGuiSettings.isOpen() && !gImGuiSettings.wasJustClosed()) {
                gGameState.setState(GameState::Paused);
                gImGuiPauseMenu.show();
            }

            if (gGameState.getState() != GameState::Paused)
                TickGameplayWorld(app.world, qResultScreen);

            if (++app.ramFrameCounter >= 60) {
                app.ramFrameCounter = 0;
                sampleRAM();
            }

            handlePostMatchReward(app.world);
            HandleResultScreenTail(app.world, qResultScreen);
        }

        UpdateAudioMix(GetFrameTime());
        UpdateMusicForState(qBoss);
        UpdateFrameUi();
        RenderDebugOverlay(app.world);
        const ImGuiIO& finalIo = ImGui::GetIO();
        const bool allowGameplayThroughFinalDevTool =
            IsDebugOverlayVisible() && gGameState.isGameplayActive() && !finalIo.WantTextInput;
        gUiInputRouter.finalize(finalIo.WantCaptureMouse && !allowGameplayThroughFinalDevTool,
                                finalIo.WantCaptureKeyboard && !allowGameplayThroughFinalDevTool,
                                gGameState.isGameplayActive());
        TickEndOfFrame(priorityQueries);
    }

    DevCaptureShutdown();
    DevAutoplayReleaseQueries();
    DoShutdown(app);
    DevAutoplayRestoreSave();
    // After shutdown, so the game window is gone and cannot cover the dialog. The only
    // non-zero exit of the loop is a failed asset load. A bot run has nobody to close it.
    if (exitCode != 0 && !DevAutoplayActive())
        ReportFatalStartupError("SpaceVivor could not load a required game asset.\n\n"
                                "One or more files in the assets folder are missing or damaged.");
    return exitCode;
}
