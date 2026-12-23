#include "app_context.hpp"
#include "app/embedded_assets.hpp"
#include "dev_autoplay.hpp"
#include "main_reset.hpp"
#include "startup.hpp"
#include "window_appearance.hpp"

#include <filesystem>
#include <iostream>
#include <stdlib.h>

#include "raylib.h"
#include "imgui.h"
#include "rlImGui.h"

#include "components/gameplay.hpp"
#include "components/input.hpp"
#include "components/meta_progression.hpp"
#include "components/physics.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/upgrades.hpp"
#include "components/combat.hpp"
#include "components/player_ship.hpp"
#include "components/vfx.hpp"
#include "core/ecs_world.hpp"
#include "core/display_settings.hpp"
#include "core/frame_stats.hpp"
#include "core/game_runtime.hpp"
#include "core/spatial_hash.hpp"
#include "core/spawn_director.hpp"
#include "data/data_registry.hpp"
#include "data/file_watcher.hpp"
#include "input/input_manager.hpp"
#include "progression/local_cache.hpp"
#include "progression/progression_manager.hpp"
#include "progression/progression_service.hpp"
#include "render/camera_state.hpp"
#include "render/sprite_renderer.hpp"
#include "systems/audio_system.hpp"
#include "ui/game_state.hpp"
#include "ui/raylib_hud.hpp"
#include "ui/imgui_main_menu.hpp"
#include "ui/imgui_pause_menu.hpp"
#include "ui/imgui_result_screen.hpp"
#include "ui/imgui_theme.hpp"
#include "ui/imgui_tech_tree.hpp"
#include "ui/imgui_upgrade_cards.hpp"
#include "ui/imgui_weapons_arsenal.hpp"
#include "systems/weapon_system.hpp"
#include "app/asset_loader.hpp"

namespace {
void AnchorWorkingDir() {
    std::filesystem::path dir;
#ifdef _WIN32
    char* pgmptr = nullptr;
    _get_pgmptr(&pgmptr);
    dir = pgmptr ? std::filesystem::path(pgmptr).parent_path() : std::filesystem::current_path();
#else
    dir = std::filesystem::current_path();
#endif
    while (!dir.empty() && dir.has_parent_path()) {
        if (std::filesystem::exists(dir / "data")) {
            std::filesystem::current_path(dir);
            return;
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir)
            break;
        dir = parent;
    }
    std::cerr << "[main] WARNING: could not find data/ directory from exe path\n";
}

void CreatePlayerEntity(flecs::world& world) {
    const GameRuntime runtime = GetGameRuntime();
    const PlayerData& pd = runtime.data->getPlayer();
    const PlayerShipDefinition& starterShip = GetPlayerShipDefinition(PlayerShipId::Vanguard);

    world.entity("Player")
        .add<PlayerTag>()
        .add<ActiveTag>()
        .set<TransformComponent>({0.f, 0.f})
        .set<VelocityComponent>({})
        .set<HPComponent>({pd.hp, pd.hp})
        .set<HitboxComponent>({pd.hitboxRadius})
        .set<PlayerStats>({pd.speed, pd.magnetRadius, pd.acceleration, pd.drag})
        .set<DashState>(
            {pd.dashSpeed, pd.dashDuration, pd.dashCooldown, pd.iframeDuration, 0.f, 0.f, 0.f, 0.f, -1.f, false, false})
        .set<MagnetState>({pd.magnetRadius, true})
        .set<RenderComponent>({pd.visualSize, starterShip.tintR, starterShip.tintG, starterShip.tintB, 255})
        .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::Player)})
        .set<PlayerShipSelection>({starterShip.id})
        .set<PlayerAbilityState>({})
        .set<GameStats>(GameStats{})
        .set<InputComponent>({})
        .set<PlayerWeapons>([&starterShip] {
            PlayerWeapons pw{};
            GiveWeapon(pw, starterShip.starterWeaponDefId);
            return pw;
        }())
        .set<UpgradeHUDState>([&pd]() {
            UpgradeHUDState hud{};
            hud.nextThresholdXP = calcUpgradeThresholdPower(1, pd.levelXpBase, pd.levelXpExponent);
            return hud;
        }())
        .set<PlayerUpgrades>({})
        .set<WeaponQueueState>({})
        .set<ResultScreenState>({})
        .set<ResultSnapshot>([] {
            ResultSnapshot snapshot{};
            snapshot.rewardApplied = true;
            return snapshot;
        }())
        .set<MetaProgressionData>({});
}

bool InitializeUiScreens(flecs::world& world) {
    gImGuiMainMenu.setWorld(&world);
    gImGuiPauseMenu.setWorld(&world);
    gImGuiWeaponsArsenal.setWorld(&world);
    gImGuiTechTree.setWorld(&world);
    gImGuiResultScreen.setWorld(&world);
    gImGuiUpgradeCards.setWorld(&world);
    gRaylibHud.setWorld(&world);
    return true;
}
} // namespace

bool RunStartup(AppContext& app) {
    const GameRuntime runtime = GetGameRuntime();

    if (!PrepareEmbeddedWorkingDir()) {
#ifdef SPACEVIVOR_EMBEDDED_ASSETS
        return false;
#else
        AnchorWorkingDir();
#endif
    }
    runtime.data->loadAll("data/");
    if (!runtime.data->isLoaded()) {
        // A bot run has nobody to close a dialog, and its log already carries the reason.
        if (DevAutoplayActive())
            std::cerr << "[main] ERROR: Failed to load one or more configuration files from data/ directory\n";
        else
            ReportFatalStartupError("SpaceVivor could not load its game data.\n\n"
                                    "One or more files in the data folder are missing or damaged.");
        return false;
    }
    runtime.input->init();
    runtime.spatial->reset(runtime.data->getPhysics().spatialHashCellSize);

#ifdef SPACEVIVOR_DEVTOOL
    gFileWatcher.init("data/");
#endif

    InitECSWorld(app.world);
    runtime.spawn->init(&app.world, runtime.data->getEnvironmentDNA(), runtime.data, runtime.camera, &gBossIncoming);
    CreatePlayerEntity(app.world);
    ResetGameplayRngForNewRun();

    gGameState.setState(GameState::Startup);
    runtime.progression->load();
    if (gLocalCache.hasUsableMeta())
        runtime.progressionService->loadIntoWorld(app.world);
    else
        std::cerr << "[main] WARNING: progression profile corrupt; skipping auto-load into world\n";

    SetAudioStreamBufferSizeDefault(1024);
    // rlImGui keeps its layout in logical client coordinates. High-DPI
    // framebuffers make those coordinates disagree with UiLayout's canvas
    // dimensions on scaled Windows displays, which clips every ImGui screen.
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(1280, 720, "SpaceVivor");
#ifdef _WIN32
    EnableDarkTitleBar(GetWindowHandle());
#endif
    ApplyDisplayMode(LoadDisplayMode());
    SetExitKey(KEY_NULL);
    // Pacing comes from vsync alone; a second SetTargetFPS limiter judders on 120/144 Hz displays.
    InitAudioDevice();
    rlImGuiBeginInitImGui();
    ImGui::StyleColorsDark();
    if (FileExists("assets/fonts/PixelifySans.ttf")) {
        ImGuiIO& fontIo = ImGui::GetIO();
        fontIo.Fonts->Clear();
        ImFontConfig fontConfig;
        fontConfig.OversampleH = 3;
        fontConfig.OversampleV = 2;
        fontIo.FontDefault =
            fontIo.Fonts->AddFontFromFileTTF("assets/fonts/PixelifySans.ttf", 20.f, &fontConfig);
        if (!fontIo.FontDefault)
            fontIo.FontDefault = fontIo.Fonts->AddFontDefault();
        ImFont* displayFont =
            fontIo.Fonts->AddFontFromFileTTF("assets/fonts/PixelifySans.ttf", 80.f, &fontConfig);
        if (!displayFont)
            displayFont = fontIo.FontDefault;
        ImFont* bodyFont = fontIo.Fonts->AddFontFromFileTTF("assets/fonts/PixelifySans.ttf", 32.f, &fontConfig);
        UiTheme::SetFonts(displayFont, bodyFont ? bodyFont : displayFont);
    }
    rlImGuiEndInitImGui();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    SetupImGuiTheme();

    if (!InitializeUiScreens(app.world))
        return false;

    AssetLoader::Initialize(app.world);

    const auto& cd = runtime.data->getCamera();
    InitCameraState(cd.baseWidth, cd.baseHeight, cd.followSpeed, cd.zoom, 0.f, 0.f);

    std::cout << "=== SpaceVivor ===\n";
    std::cout << "Enemies in registry: " << runtime.data->enemyCount() << '\n';
    std::cout << "SpawnDirector: threat level " << runtime.spawn->threatLevel() << '\n';
    return true;
}
