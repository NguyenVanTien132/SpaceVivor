cmake_minimum_required(VERSION 3.25)

project(SpaceVivor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(VCPKG_APPLOCAL_DEPS OFF)

# One self-contained exe: static CRT/libraries (use the x64-windows-static-release
# triplet) with data/ and assets/ embedded as a resource and unpacked on first run.
option(SPACEVIVOR_SINGLE_EXE "Build SpaceVivor as a single portable executable" OFF)
if(WIN32)
    enable_language(RC)
endif()
if(SPACEVIVOR_SINGLE_EXE)
    if(NOT WIN32)
        message(FATAL_ERROR "SPACEVIVOR_SINGLE_EXE is only supported on Windows")
    endif()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Debug builds always have the dev-tool. This option adds it to an optimized build (demo preset).
option(SPACEVIVOR_DEVTOOL "Compile the developer tools into the game" OFF)
if(SPACEVIVOR_DEVTOOL AND SPACEVIVOR_SINGLE_EXE)
    message(FATAL_ERROR "The single-file release exe must not contain the dev-tool")
endif()

# Multi-config (Ninja Multi-Config): pick vcpkg runtime bin dir per config at build time.
set(VCPKG_RUNTIME_BIN_DIR "$<IF:$<CONFIG:Debug>,${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows/debug/bin,${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows/bin>")

if(MSVC)
    add_compile_options(/EHsc /utf-8)
endif()

find_package(raylib CONFIG REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(flecs CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)


include(CTest)

set(APP_SOURCES
    src/main.cpp
    src/app/main_reset.cpp
    src/app/main_rewards.cpp
    src/app/main_shutdown.cpp
    src/app/startup.cpp
    src/app/dev_capture.cpp
    src/app/dev_autoplay.cpp
    src/app/main_loop.cpp
    src/app/asset_loader.cpp
    src/app/embedded_assets.cpp
)

set(CORE_SOURCES
    src/core/ecs_world.cpp
    src/core/pool_manager.cpp
    src/core/spawn_director.cpp
    src/core/spawn_director_boss.cpp
    src/core/spawn_director_pressure.cpp
    src/core/spawn_director_pickups.cpp
    src/core/frame_stats.cpp
    src/core/display_settings.cpp
    src/core/game_runtime.cpp
    src/core/spatial_hash.cpp
    src/core/spawn_director_model.cpp
    src/core/spawn_placement.cpp
)

set(DATA_SOURCES
    src/data/data_registry_active_abilities.cpp
    src/data/data_registry_ai_config.cpp
    src/data/data_registry_balance_config.cpp
    src/data/data_registry_boss_abilities.cpp
    src/data/data_registry_bullet_effects.cpp
    src/data/data_registry.cpp
    src/data/data_registry_audio.cpp
    src/data/data_registry_enemies.cpp
    src/data/data_registry_environment_dna.cpp
    src/data/data_registry_vfx.cpp
    src/data/data_registry_weapons.cpp
    src/data/data_registry_upgrades.cpp
    src/data/json_utils.cpp
    src/data/file_watcher.cpp
)

set(INPUT_SOURCES
    src/input/input_manager.cpp
)

set(RENDER_SOURCES
    src/render/hazard_renderer.cpp
    src/render/special_enemy_renderer.cpp
    src/render/visual_style.cpp
    src/render/hull_overlay.cpp
    src/render/sprite_renderer.cpp
    src/render/sprite_anim.cpp
    src/render/display_canvas.cpp
    src/render/ui_layout.cpp
    src/render/camera_state.cpp
    src/render/world_renderer.cpp
    src/render/engine_trail.cpp
    src/render/effect_field_renderer.cpp
    src/render/screen_overlay_renderer.cpp
    src/render/player_world_hud_renderer.cpp
    src/render/render_target_presenter.cpp
    src/render/screen_fade.cpp
    src/render/background_renderer.cpp
    src/render/menu_background.cpp
    src/render/ui_textures.cpp
)


set(SYSTEM_SOURCES
    src/systems/movement_system.cpp
    src/systems/player_movement_system.cpp
    src/systems/enemy_ai_shared.cpp
    src/systems/enemy_ai_system.cpp
    src/systems/render_system.cpp
    src/systems/debug_system.cpp
    src/systems/devtool_perf.cpp
    src/systems/input_system.cpp
    src/systems/camera_system.cpp
    src/systems/spatial_hash_system.cpp
    src/systems/collision_system.cpp
    src/systems/combat_system.cpp
    src/systems/pickup_system.cpp
    src/systems/weapon_system.cpp
    src/systems/bullet_hit_system.cpp
    src/systems/weapon_rules.cpp
    src/systems/weapon_targeting.cpp
    src/systems/bullet_factory.cpp
    src/systems/bullet_effect_system.cpp
    src/systems/gem_system.cpp
    src/systems/collector_system.cpp
    src/systems/upgrade_hud_system.cpp
    src/systems/upgrade_bonuses.cpp
    src/systems/boss_ability_system.cpp
    src/systems/enemy_mutation.cpp
    src/systems/screen_noise.cpp
    src/systems/player_ability_system.cpp
    src/systems/ability_effects.cpp
    src/systems/suppression.cpp
    src/systems/hazard_system.cpp
    src/systems/hazard_spawn.cpp
    src/systems/hazard_damage.cpp
    src/systems/hazard_movement.cpp
    src/systems/hazard_asteroids.cpp
    src/systems/special_enemy_system.cpp
    src/systems/audio_system.cpp
    src/systems/music_system.cpp
    src/systems/vfx_system.cpp
    src/systems/vfx_cue.cpp
)

set(PROGRESSION_SOURCES
    src/progression/progression_manager.cpp
    src/progression/local_cache.cpp
    src/progression/progression_json.cpp
    src/progression/progression_service.cpp
)

set(UI_SOURCES
    src/ui/game_state.cpp
    src/ui/imgui_pause_menu.cpp
    src/ui/imgui_credits.cpp
    src/ui/imgui_main_menu.cpp
    src/ui/imgui_settings.cpp
    src/ui/imgui_result_screen.cpp
    src/ui/imgui_weapons_arsenal.cpp
    src/ui/imgui_upgrade_cards.cpp
    src/ui/imgui_tech_tree.cpp
    src/ui/imgui_theme.cpp
    src/ui/raylib_hud.cpp
    src/ui/ui_input_router.cpp
)

add_library(rlImGui STATIC
    third_party/rlImGui/rlImGui.cpp
)

target_include_directories(rlImGui PUBLIC
    third_party/rlImGui
)

target_link_libraries(rlImGui PUBLIC
    raylib
    glfw
    imgui::imgui
)

set(SPACEVIVOR_EXTRA_SOURCES "")
if(SPACEVIVOR_SINGLE_EXE)
    # F10 capture and the autoplay bot stay out of the shipped exe; their headers provide no-ops.
    list(REMOVE_ITEM APP_SOURCES src/app/dev_capture.cpp src/app/dev_autoplay.cpp)
    add_executable(pack_assets tools/pack_assets.cpp)

    set(SPACEVIVOR_PACK_FILE "${CMAKE_BINARY_DIR}/embedded/game_pack.bin")
    file(GLOB_RECURSE SPACEVIVOR_PACK_INPUTS CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/data/*" "${CMAKE_SOURCE_DIR}/assets/*")
    add_custom_command(
        OUTPUT "${SPACEVIVOR_PACK_FILE}"
        COMMAND pack_assets "${CMAKE_SOURCE_DIR}" "${SPACEVIVOR_PACK_FILE}" data assets
        DEPENDS pack_assets ${SPACEVIVOR_PACK_INPUTS}
        COMMENT "Packing data/ and assets/ into the executable")

    # RCDATA resource id 1 is read back by src/app/embedded_assets.cpp.
    set(SPACEVIVOR_PACK_RC "${CMAKE_BINARY_DIR}/embedded/game_pack.rc")
    file(WRITE "${SPACEVIVOR_PACK_RC}" "1 RCDATA \"${SPACEVIVOR_PACK_FILE}\"\n")
    set_source_files_properties("${SPACEVIVOR_PACK_RC}" PROPERTIES
        OBJECT_DEPENDS "${SPACEVIVOR_PACK_FILE}")
    list(APPEND SPACEVIVOR_EXTRA_SOURCES "${SPACEVIVOR_PACK_RC}")
endif()

add_executable(SpaceVivor
    ${SPACEVIVOR_EXTRA_SOURCES}
    ${APP_SOURCES}
    ${CORE_SOURCES}
    ${DATA_SOURCES}
    ${INPUT_SOURCES}
    ${RENDER_SOURCES}
    ${SYSTEM_SOURCES}
    ${PROGRESSION_SOURCES}
    ${UI_SOURCES}
)

target_link_libraries(SpaceVivor PRIVATE
    raylib
    flecs::flecs_static
    imgui::imgui
    rlImGui
    nlohmann_json::nlohmann_json
)

if(WIN32)
    # GLFW also uses this named resource for the game window icon.
    set(SPACEVIVOR_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/spacevivor.ico")
    set(SPACEVIVOR_ICON_RC "${CMAKE_CURRENT_BINARY_DIR}/spacevivor_icon.rc")
    file(CONFIGURE OUTPUT "${SPACEVIVOR_ICON_RC}"
        CONTENT "GLFW_ICON ICON \"@SPACEVIVOR_ICON@\"\n" @ONLY)
    set_source_files_properties("${SPACEVIVOR_ICON_RC}" PROPERTIES
        OBJECT_DEPENDS "${SPACEVIVOR_ICON}")
    target_sources(SpaceVivor PRIVATE src/app/window_appearance.cpp "${SPACEVIVOR_ICON_RC}")
    target_link_libraries(SpaceVivor PRIVATE
        dwmapi
        psapi
    )
endif()

target_compile_options(SpaceVivor PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /wd4100>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wunused -Wunreachable-code>
)


target_include_directories(SpaceVivor PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/third_party/rlImGui
)

target_compile_definitions(SpaceVivor PRIVATE
    $<$<OR:$<CONFIG:Debug>,$<BOOL:${SPACEVIVOR_DEVTOOL}>>:SPACEVIVOR_DEVTOOL>)
if(SPACEVIVOR_DEVTOOL)
    set_target_properties(SpaceVivor PROPERTIES OUTPUT_NAME SpaceVivor-Demo)
endif()

if(SPACEVIVOR_SINGLE_EXE)
    target_compile_definitions(SpaceVivor PRIVATE SPACEVIVOR_EMBEDDED_ASSETS)
    # Static raylib does not carry its Win32 system dependencies with it. Attaching them to
    # raylib (not to SpaceVivor) makes CMake place them after raylib.lib on the link line.
    target_link_libraries(raylib INTERFACE winmm gdi32 user32 shell32 opengl32)
    # raylib exports CloseWindow/ShowCursor/PlaySound, the same names as user32/winmm
    # import thunks. vcpkg's raylib uses an external glfw3, so statically linking both
    # reports LNK2005. GLFW and raylib reach the Win32 versions through __imp_ symbols.
    # /FORCE:MULTIPLE keeps the first definition, so raylib.lib must precede winmm/user32:
    # otherwise every PlaySound() call lands in winmm and sound effects are silent.
    target_link_options(SpaceVivor PRIVATE /FORCE:MULTIPLE /ignore:4006)
    # GUI subsystem: no console window for players. main() stays the entry point.
    target_link_options(SpaceVivor PRIVATE
        /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
    add_custom_command(TARGET SpaceVivor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_SOURCE_DIR}/exe"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:SpaceVivor>" "${CMAKE_SOURCE_DIR}/exe/SpaceVivor.exe"
        COMMENT "Copying single-file executable to exe/")
else()
    add_custom_command(TARGET SpaceVivor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${VCPKG_RUNTIME_BIN_DIR}"
            "$<TARGET_FILE_DIR:SpaceVivor>"
        COMMENT "Copying vcpkg runtime DLLs to build output"
    )
endif()

# data/ and assets/ are read from source root at runtime (working dir = project root).
# Run exe from E:/My_Folder/Game/; no copy needed.
set_target_properties(SpaceVivor PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)

if(BUILD_TESTING)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)

    # 1. Main Official Unit Tests Target (spacevivor_gtests)
    add_executable(spacevivor_gtests
        tests/spatial_hash_tests.cpp
        tests/pool_manager_tests.cpp
        tests/spawn_director_tests.cpp
        tests/data_registry_malformed_tests.cpp
        tests/weapon_system_tests.cpp
        tests/progression_json_tests.cpp
        tests/progression_manager_tests.cpp
        tests/local_cache_tests.cpp
        tests/weapon_targeting_tests.cpp
        tests/sprite_anim_tests.cpp
        tests/devtool_commands_tests.cpp
        tests/vfx_cue_tests.cpp
        tests/engine_trail_tests.cpp
        src/render/sprite_anim.cpp
        src/render/engine_trail.cpp
        src/core/spatial_hash.cpp
        src/core/pool_manager.cpp
        src/core/spawn_director_model.cpp
        src/systems/weapon_rules.cpp
        src/systems/weapon_targeting.cpp
        src/systems/vfx_cue.cpp
        ${PROGRESSION_SOURCES}
        ${DATA_SOURCES}
    )
    target_link_libraries(spacevivor_gtests PRIVATE
        GTest::gtest
        GTest::gtest_main
        flecs::flecs_static
        raylib
        nlohmann_json::nlohmann_json
    )
    target_include_directories(spacevivor_gtests PRIVATE ${CMAKE_SOURCE_DIR}/include)
    if(WIN32)
        target_link_libraries(spacevivor_gtests PRIVATE psapi)
    endif()
    add_test(NAME spacevivor_gtests COMMAND spacevivor_gtests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

    # A/B switches exist only with the flag. Their own target keeps it away from the
    # other test targets and from spacevivor_balance, the release equivalence check.
    add_executable(spacevivor_devtool_tests
        tests/devtool_ab_tests.cpp
        tests/spatial_hash_tests.cpp
        tests/pool_manager_tests.cpp
        src/core/spatial_hash.cpp
        src/core/pool_manager.cpp
        src/systems/devtool_perf.cpp
    )
    target_compile_definitions(spacevivor_devtool_tests PRIVATE SPACEVIVOR_DEVTOOL)
    target_link_libraries(spacevivor_devtool_tests PRIVATE
        GTest::gtest
        GTest::gtest_main
        flecs::flecs_static
        raylib
    )
    target_include_directories(spacevivor_devtool_tests PRIVATE ${CMAKE_SOURCE_DIR}/include)
    add_test(NAME spacevivor_devtool_tests COMMAND spacevivor_devtool_tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

    # 2. System tests that run real systems against a mocked presentation layer
    if(TRUE)
        add_executable(spacevivor_system_tests
            tests/combat_system_tests.cpp
            tests/integration_test.cpp
            tests/special_enemy_tests.cpp
            tests/crowd_separation_tests.cpp
            tests/boss_spray_tests.cpp
            src/input/input_manager.cpp
            src/core/spatial_hash.cpp
            src/systems/spatial_hash_system.cpp
            src/core/pool_manager.cpp
            src/core/spawn_director_model.cpp
            src/render/camera_state.cpp
            src/systems/combat_system.cpp
            src/systems/collision_system.cpp
            src/systems/weapon_rules.cpp
            src/systems/boss_ability_system.cpp
            src/systems/enemy_mutation.cpp
            src/systems/screen_noise.cpp
            src/systems/player_ability_system.cpp
            src/systems/ability_effects.cpp
            src/systems/suppression.cpp
            src/systems/hazard_system.cpp
            src/systems/hazard_spawn.cpp
            src/systems/hazard_damage.cpp
            src/systems/hazard_movement.cpp
            src/systems/hazard_asteroids.cpp
            src/systems/special_enemy_system.cpp
            src/systems/movement_system.cpp
            src/systems/enemy_ai_shared.cpp
            src/systems/enemy_ai_system.cpp
            src/systems/gem_system.cpp
            src/systems/collector_system.cpp
            src/systems/player_movement_system.cpp
            src/systems/upgrade_bonuses.cpp
            src/systems/pickup_system.cpp
            src/systems/weapon_system.cpp
            src/systems/weapon_targeting.cpp
            src/systems/bullet_hit_system.cpp
            src/systems/bullet_factory.cpp
            src/systems/vfx_cue.cpp
            ${DATA_SOURCES}
        )
        target_link_libraries(spacevivor_system_tests PRIVATE
            GTest::gtest
            GTest::gtest_main
            flecs::flecs_static
            raylib
            nlohmann_json::nlohmann_json
        )
        target_include_directories(spacevivor_system_tests PRIVATE ${CMAKE_SOURCE_DIR}/include)
        if(WIN32)
            target_link_libraries(spacevivor_system_tests PRIVATE psapi)
        endif()
        add_test(NAME spacevivor_system_tests COMMAND spacevivor_system_tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    endif()

    # CPU-only balance runner: the same ECS registration and gameplay sources.
    # Only platform input, drawing, debug UI and audio output are stubbed.
    set(BALANCE_SYSTEM_SOURCES ${SYSTEM_SOURCES})
    list(REMOVE_ITEM BALANCE_SYSTEM_SOURCES
        src/systems/input_system.cpp src/systems/render_system.cpp
        src/systems/debug_system.cpp src/systems/devtool_perf.cpp src/systems/audio_system.cpp
        src/systems/music_system.cpp)
    add_executable(spacevivor_balance
        tests/balance_runner.cpp
        src/core/ecs_world.cpp src/core/pool_manager.cpp src/core/spatial_hash.cpp
        src/core/spawn_director.cpp src/core/spawn_director_boss.cpp src/core/spawn_director_pressure.cpp src/core/spawn_director_pickups.cpp src/core/spawn_director_model.cpp
        src/core/spawn_placement.cpp src/render/camera_state.cpp
        ${BALANCE_SYSTEM_SOURCES} ${DATA_SOURCES})
    target_include_directories(spacevivor_balance PRIVATE ${CMAKE_SOURCE_DIR}/include)
    target_link_libraries(spacevivor_balance PRIVATE flecs::flecs_static raylib nlohmann_json::nlohmann_json)
    add_test(NAME spacevivor_director_regressions COMMAND spacevivor_balance --director-regressions WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME spacevivor_presentation_regressions COMMAND spacevivor_balance --presentation-regressions WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME spacevivor_pipeline_regressions COMMAND spacevivor_balance --pipeline-regressions WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_custom_command(TARGET spacevivor_balance POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${VCPKG_RUNTIME_BIN_DIR}" "$<TARGET_FILE_DIR:spacevivor_balance>")

    # Report benchmark: the balance runner's sources with the flag, for the A/B switches.
    # spacevivor_balance stays flagless for the equivalence check. Timing runs refuse anything
    # but a plain Release build; CTest runs the short self-checking mode.
    add_executable(spacevivor_benchmark
        tests/benchmark_runner.cpp
        src/core/ecs_world.cpp src/core/pool_manager.cpp src/core/spatial_hash.cpp
        src/core/spawn_director.cpp src/core/spawn_director_boss.cpp src/core/spawn_director_pressure.cpp src/core/spawn_director_pickups.cpp src/core/spawn_director_model.cpp
        src/core/spawn_placement.cpp src/render/camera_state.cpp
        ${BALANCE_SYSTEM_SOURCES} ${DATA_SOURCES})
    target_compile_definitions(spacevivor_benchmark PRIVATE SPACEVIVOR_DEVTOOL)
    target_include_directories(spacevivor_benchmark PRIVATE ${CMAKE_SOURCE_DIR}/include)
    target_link_libraries(spacevivor_benchmark PRIVATE flecs::flecs_static raylib nlohmann_json::nlohmann_json)
    set_source_files_properties(tests/benchmark_runner.cpp PROPERTIES
        COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/W4>")
    add_test(NAME spacevivor_benchmark_quick
        COMMAND spacevivor_benchmark --quick --out ${CMAKE_BINARY_DIR}/benchmark-quick/$<CONFIG>
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()

# MSVC ASan executables depend on clang_rt.asan_dynamic-x86_64.dll. The runtime
# is not a vcpkg dependency, so copy it beside every ASan target for CTest and
# direct launches to work outside a developer-shell PATH.
if(MSVC AND CMAKE_CXX_FLAGS MATCHES "fsanitize=address")
    get_filename_component(SPACEVIVOR_MSVC_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(SPACEVIVOR_ASAN_RUNTIME
        "${SPACEVIVOR_MSVC_BIN_DIR}/clang_rt.asan_dynamic-x86_64.dll")
    if(NOT EXISTS "${SPACEVIVOR_ASAN_RUNTIME}")
        message(FATAL_ERROR "MSVC ASan runtime not found: ${SPACEVIVOR_ASAN_RUNTIME}")
    endif()

    foreach(SPACEVIVOR_ASAN_TARGET
            SpaceVivor
            spacevivor_gtests
            spacevivor_devtool_tests
            spacevivor_benchmark
            spacevivor_system_tests
            spacevivor_balance)
        if(TARGET ${SPACEVIVOR_ASAN_TARGET})
            add_custom_command(TARGET ${SPACEVIVOR_ASAN_TARGET} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${SPACEVIVOR_ASAN_RUNTIME}"
                    "$<TARGET_FILE_DIR:${SPACEVIVOR_ASAN_TARGET}>"
                COMMENT "Copying MSVC AddressSanitizer runtime")
        endif()
    endforeach()
endif()
