#include "systems/debug_system.hpp"

#ifdef SPACEVIVOR_DEVTOOL

#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/physics.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "core/frame_stats.hpp"
#include "core/game_runtime.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "core/spawn_director.hpp"
#include "data/data_registry.hpp"
#include "data/file_watcher.hpp"
#include "progression/progression_manager.hpp"
#include "progression/progression_service.hpp"
#include "render/camera_state.hpp"
#include "render/engine_trail.hpp"
#include "render/render_helpers.hpp"
#include "render/sprite_renderer.hpp"
#include "render/ui_layout.hpp"
#include "rlImGui.h"
#include "systems/upgrade_hud_system.hpp"
#include "systems/devtool_commands.hpp"
#include "systems/devtool_perf.hpp"
#include "systems/devtool_state.hpp"
#include "systems/hazard_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_cue.hpp"
#include "systems/weapon_rules.hpp"
#include "systems/weapon_system.hpp"
#include "ui/presentation_labels.hpp"

#include "imgui.h"
#include "imgui_internal.h"
#include <nlohmann/json.hpp>
#include <raylib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr const char* kEnemyIds[] = {"mimic", "beta", "hollow", "gamma", "carrier", "toxic", "bomber", "sonic"};
// Rows past the spawnable ids are counted only: Collector and Boss have their own spawn paths.
constexpr const char* kEnemyLabels[] = {"Mimic", "Beta",   "Hollow", "Gamma",     "Carrier",
                                        "Toxic", "Bomber", "Sonic",  "Collector", "Boss"};
constexpr SpriteType kEnemySprites[] = {SpriteType::Mimic, SpriteType::Beta,   SpriteType::Hollow, SpriteType::Gamma,
                                        SpriteType::Carrier, SpriteType::Toxic, SpriteType::Bomber, SpriteType::Sonic,
                                        SpriteType::Collector, SpriteType::Boss};
constexpr int kEnemyTypeCount = static_cast<int>(std::size(kEnemyIds));
constexpr int kEnemyRowCount = static_cast<int>(std::size(kEnemyLabels));
static_assert(std::size(kEnemySprites) == std::size(kEnemyLabels));
constexpr int kMaxDebugEnemyBatch = 2048;
constexpr int kMaxBossThreat = 20;
constexpr const char* kPoolNames[] = {"Enemy",       "Bullet",   "Gem",  "Health pickup", "Magnet",
                                       "Damage text", "Asteroid", "Mine", "Black hole"};
static_assert(std::size(kPoolNames) == static_cast<size_t>(PoolType::COUNT));
constexpr std::array<float, 4> kDebugTimeScales = {1.f, 2.f, 4.f, 8.f};
constexpr float kPanelFontScale = .8f;
constexpr float kPanelWidthEm = 30.f;
constexpr int kFrameHistory = 240;
constexpr double kPerfSamplePeriod = .25; // seconds, keeps the numbers readable
constexpr int kSystemTableRows = 7;
constexpr ImGuiTableFlags kCompactTableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH;
constexpr ImGuiWindowFlags kPanelFlags =
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize;

struct DebugQueries {
    flecs::query<const HPComponent> qPlayerHp;
    flecs::query<const SpriteComponent> qEnemySprites;
    flecs::query<const SpriteComponent> qDevEnemySprites;
    flecs::query<PlayerWeapons, PlayerUpgrades, GameStats> qPlayerState;
    flecs::query<const ResultScreenState> qResultState;
    flecs::query<const TransformComponent, const HitboxComponent> qHashed; // what the hash system inserts
    flecs::query<const TransformComponent, const HitboxComponent> qPlayerBody;
};

struct HashGridOverlay {
    bool visible = false;
    bool cells = true;
    bool heat = true;
    bool hitboxes = true;
    bool playerQuery = true;
    int queryCandidates = -1; // last drawn player query, -1 when it was not drawn
    int queryCells = 0;
};

struct DebugUiState {
    int enemyType = 0;
    int enemyCount = 1;
    int bossThreat = 2;
    DevContext context = DevContext::Menu;
    std::string status;
    double statusUntil = 0.0;
    int sceneEnemies = -1; // active enemies, and since when that number has not changed
    double sceneSince = 0.0;
};

struct PerfState {
    std::array<float, kFrameHistory> frameMs{};
    int frameCursor = 0;
    int frameCount = 0;
    SystemTimeSampler systems;
    SpatialHash::CellStats cells;
    uint64_t candidates = 0; // mean per world step over the last sample window
    uint64_t lastCandidatesTotal = 0;
    int64_t lastStep = 0;
    int entities = 0;
    int archetypes = 0;
    double lastSample = 0.0;
    uint64_t lastCreated = 0;
    uint64_t lastDestroyed = 0;
    float createdPerSec = 0.f;
    float destroyedPerSec = 0.f;
};

std::shared_ptr<DebugQueries> gDebugQueries;
DebugUiState gDebugUiState;
PerfState gPerf;
HashGridOverlay gGrid;
bool gDebugOverlayVisible = false;
float gDebugTimeScale = kDebugTimeScales.front();

void CycleDebugTimeScale() {
    const auto current = std::find(kDebugTimeScales.begin(), kDebugTimeScales.end(), gDebugTimeScale);
    const auto next = current == kDebugTimeScales.end() || std::next(current) == kDebugTimeScales.end()
                          ? kDebugTimeScales.begin()
                          : std::next(current);
    gDebugTimeScale = *next;
    std::cout << "[DevTool] Time warp: " << gDebugTimeScale << "x\n";
}

int CountDevEnemies(const std::shared_ptr<DebugQueries>& q) {
    if (!q)
        return 0;
    return static_cast<int>(q->qDevEnemySprites.count());
}

std::array<int, kEnemyRowCount> CountEnemyTypes(const flecs::query<const SpriteComponent>& query) {
    std::array<int, kEnemyRowCount> counts{};
    query.each([&](const SpriteComponent& sprite) {
        for (int i = 0; i < kEnemyRowCount; ++i)
            if (sprite.type == static_cast<uint8_t>(kEnemySprites[i]))
                ++counts[i];
    });
    return counts;
}

bool Can(DevCommand command) {
    return DevCommandAllowed(command, gDebugUiState.context);
}

void SetStatus(const std::string& message) {
    gDebugUiState.status = message;
    gDebugUiState.statusUntil = GetTime() + 4.0;
    std::cout << "[DevTool] " << message << "\n";
}

bool CommandButton(const char* label, DevCommand command, const ImVec2& size) {
    ImGui::BeginDisabled(!Can(command));
    const bool clicked = ImGui::Button(label, size);
    ImGui::EndDisabled();
    return clicked;
}

void AddPlayerXP(flecs::world& world) {
    if (!Can(DevCommand::EditLoadout))
        return;
    world.query_builder<GameStats>().with<PlayerTag>().with<ActiveTag>().build().each(
        [](GameStats& stats) { stats.xp += 50.f; });
}

void ReloadLocalProgression(flecs::world& world) {
    if (!Can(DevCommand::ReloadProgression))
        return;
    const GameRuntime runtime = GetGameRuntime();
    runtime.progression->load();
    const nlohmann::json& data = runtime.progression->syncMeta();
    std::cout << "[F3] local progression data=" << data.dump() << "\n";
    runtime.progressionService->applyMetaJsonToWorld(world, data);
}

void SpawnBoss() {
    if (Can(DevCommand::Spawn))
        gSpawnDirector.spawnBossForDebug(gSpawnDirector.threatLevel());
}

void SpawnPickupSet(flecs::world& world) {
    if (Can(DevCommand::Spawn))
        SpawnWeaponSet(world, 0.f, 0.f);
}

bool PlayerPosition(flecs::world& world, float& x, float& y) {
    bool found = false;
    world.query_builder<const TransformComponent>().with<PlayerTag>().with<ActiveTag>().build().each(
        [&](const TransformComponent& t) {
            x = t.x;
            y = t.y;
            found = true;
        });
    return found;
}

enum class DevHazard { Asteroid, BlackHole, Mine };

// The gameplay spawn functions own caps and setup. Only the position, around the player, is chosen here.
void SpawnHazard(flecs::world& world, DevHazard kind) {
    float px = 0.f, py = 0.f;
    if (!Can(DevCommand::Spawn) || !PlayerPosition(world, px, py))
        return;
    const float angle = static_cast<float>(GetRandomValue(0, 359)) * DEG2RAD;
    const float dx = std::cos(angle), dy = std::sin(angle);
    flecs::entity spawned;
    const char* name = "Mine";
    if (kind == DevHazard::Asteroid) {
        const auto& cfg = gDataRegistry.getHazards();
        const float speed = .5f * (cfg.asteroidSpeedMin + cfg.asteroidSpeedMax) * gDataRegistry.worldSpeedScale();
        spawned = SpawnAsteroid(world, px + dx * 520.f, py + dy * 520.f, angle + PI, speed);
        name = "Asteroid";
    } else if (kind == DevHazard::BlackHole) {
        spawned = SpawnEnvironmentBlackHole(world, px + dx * 390.f, py + dy * 390.f);
        name = "Black hole";
    } else {
        spawned = SpawnEnemyMine(world, flecs::entity{}, px + dx * 220.f, py + dy * 220.f);
    }
    SetStatus(std::string(name) + (spawned.is_valid() ? " spawned" : " not spawned: cap reached or time stopped"));
}

void SpawnPickup(PoolType type) {
    if (!Can(DevCommand::Spawn))
        return;
    // A full pool would count as an acquire failure, which the Perf tab reports as a gameplay problem.
    if (gPoolManager.available(type) <= 0) {
        SetStatus("Pickup pool full");
        return;
    }
    if (type == PoolType::HealthPickup)
        gSpawnDirector.spawnHealthPickupForDebug();
    else
        gSpawnDirector.spawnMagnetBoostForDebug();
}

void SpawnDebugEnemies(const std::shared_ptr<DebugQueries>& q) {
    if (!q || !Can(DevCommand::Spawn) || gDebugUiState.enemyType < 0 || gDebugUiState.enemyType >= kEnemyTypeCount)
        return;

    const int requested = std::clamp(gDebugUiState.enemyCount, 1, kMaxDebugEnemyBatch);
    // Stop at capacity so the acquire-failure metric only counts real gameplay failures.
    const int amount = std::min(requested, gPoolManager.available(PoolType::Enemy));
    for (int i = 0; i < amount; ++i)
        gSpawnDirector.spawnEnemyForDebug(kEnemyIds[gDebugUiState.enemyType]);
    if (amount < requested)
        SetStatus("Enemy pool full: spawned " + std::to_string(amount) + " of " + std::to_string(requested));
}

void DespawnDebugEnemies(const std::shared_ptr<DebugQueries>& q) {
    if (!q || !Can(DevCommand::Spawn))
        return;

    const int amount = std::clamp(gDebugUiState.enemyCount, 1, kMaxDebugEnemyBatch);
    const SpriteType selectedType = kEnemySprites[gDebugUiState.enemyType];
    std::vector<flecs::entity> victims;
    victims.reserve(static_cast<size_t>(amount));

    // DeadTag is excluded. CombatSystem owns natural death processing and will
    // release those pooled entities; touching them here could double-release.
    q->qDevEnemySprites.each([&](flecs::entity e, const SpriteComponent& sprite) {
        if (static_cast<int>(victims.size()) >= amount)
            return;
        if (static_cast<SpriteType>(sprite.type) != selectedType)
            return;
        victims.push_back(e);
    });

    for (flecs::entity e : victims) {
        if (!e.is_alive() || !e.has<ActiveTag>() || e.has<DeadTag>())
            continue;
        gPoolManager.release(e, PoolType::Enemy);
    }
}

void ModifyUpgrade(flecs::world& world, int id, int delta) {
    if (!Can(DevCommand::EditLoadout) || id < 0 || id >= kUpgradeCount || (delta != -1 && delta != 1))
        return;

    world.query_builder<PlayerUpgrades, GameStats>().with<PlayerTag>().with<ActiveTag>().build().each(
        [id, delta](PlayerUpgrades& upgrades, GameStats& stats) {
            int current = static_cast<int>(upgrades.stacks[id]);
            if (delta > 0 && !CanAddUpgradeStack(static_cast<UpgradeID>(id), upgrades))
                return;
            if (delta < 0 && current <= 0)
                return;

            current += delta;
            upgrades.stacks[id] = static_cast<uint8_t>(current);
            int totalStacks = 0;
            for (int stack : upgrades.stacks)
                totalStacks += stack;
            stats.upgradeCount = totalStacks;
            RecomputeUpgradeBonuses(upgrades);
        });
}

// slot is the 0-based row in the Arsenal list (base forms, ids < 20, registry order).
void ModifyWeapon(flecs::world& world, int slot, bool add) {
    if (!Can(DevCommand::EditLoadout))
        return;
    const WeaponDef* found = nullptr;
    int row = 0;
    for (const WeaponDef& w : gDataRegistry.getAllWeapons()) {
        if (w.id >= 20)
            continue;
        if (row++ == slot) {
            found = &w;
            break;
        }
    }
    if (!found)
        return;
    const WeaponDef& baseDef = *found;

    world.query_builder<PlayerWeapons>().with<PlayerTag>().with<ActiveTag>().build().each(
        [&baseDef, add](PlayerWeapons& weapons) {
            const int before = weapons.count;
            const std::string name = WeaponDisplayName(baseDef.name);
            if (add) {
                SetStatus(DevAddWeapon(weapons, baseDef) ? "Added " + name : "Inventory full: " + name + " not added");
            } else if (!DevRemoveWeapon(weapons, baseDef)) {
                SetStatus(name + " is not equipped");
            } else {
                SetStatus((weapons.count == before ? "Ultimate replaced by one copy: " : "Removed ") + name);
            }
        });
}

void ProcessShortcuts(flecs::world& world) {
    if (ImGui::GetIO().WantTextInput)
        return;
    if (IsKeyPressed(KEY_F1))
        SpawnPickupSet(world);
    if (IsKeyPressed(KEY_F2))
        AddPlayerXP(world);
    if (IsKeyPressed(KEY_F3))
        ReloadLocalProgression(world);
    if (IsKeyPressed(KEY_F4))
        SpawnBoss();
    if (IsKeyPressed(KEY_F5))
        gDevToolPlayerInvincible = !gDevToolPlayerInvincible;
    if (IsKeyPressed(KEY_F6))
        CycleDebugTimeScale();

    const bool ctrlDown = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    const bool shiftDown = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (!ctrlDown && IsKeyPressed(KEY_F7)) {
        gSpatialHash.setBruteForce(!gSpatialHash.bruteForce());
        SetStatus(gSpatialHash.bruteForce() ? "Broad-phase: brute force" : "Broad-phase: spatial hash");
    }
    if (!ctrlDown && IsKeyPressed(KEY_F8)) {
        gPoolManager.setDirectMode(!gPoolManager.directMode());
        SetStatus(gPoolManager.directMode() ? "Allocation: direct create/destroy" : "Allocation: object pool");
    }
    if (ctrlDown && IsKeyPressed(KEY_F7)) {
        gDevToolHoldFire = !gDevToolHoldFire;
        SetStatus(gDevToolHoldFire ? "Hold fire: ON" : "Hold fire: OFF");
    }
    if (ctrlDown && IsKeyPressed(KEY_F8)) {
        gDevToolStopDirector = !gDevToolStopDirector;
        SetStatus(gDevToolStopDirector ? "Director: stopped" : "Director: running");
    }
    if (IsKeyPressed(KEY_F11)) {
        gGrid.visible = !gGrid.visible;
        SetStatus(gGrid.visible ? "Hash grid: ON" : "Hash grid: OFF");
    }
    if (ctrlDown == shiftDown)
        return;

    // Keys 1..9 = Arsenal rows 1..9, key 0 = row 10.
    for (int key = 0; key <= 9; ++key) {
        if (!IsKeyPressed(KEY_ZERO + key) && !IsKeyPressed(KEY_KP_0 + key))
            continue;
        ModifyWeapon(world, key == 0 ? 9 : key - 1, ctrlDown);
    }
}

ImVec2 GridCell(int columns) {
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    return {(ImGui::GetContentRegionAvail().x - gap * (columns - 1)) / columns, 0.f};
}

void RightText(const std::string& text, float align = 1.f) {
    const float slack = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(text.c_str()).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + slack * align);
    ImGui::TextUnformatted(text.c_str());
}

void SetupGroupGap() {
    ImGui::TableSetupColumn("##gap", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * .9f);
}

// Each group of columns starts with a name, then right-aligned numbers, then one gap column.
void NumericHeaderRow(int groupSize) {
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    for (int column = 0; column < ImGui::TableGetColumnCount(); ++column) {
        const int position = column % (groupSize + 1);
        if (position == groupSize)
            continue;
        ImGui::TableSetColumnIndex(column);
        const char* name = ImGui::TableGetColumnName(column);
        if (position == 0)
            ImGui::TextUnformatted(name);
        else
            RightText(name);
    }
    ImGui::PopStyleColor();
}

void DrawPerfBar() {
    ImGui::Text("FPS %d   Frame %.2f ms   World step %.2f ms   RAM %zu MB", GetFPS(), GetFrameTime() * 1000.f,
                gFrameStats.ecsTimeMs, gFrameStats.ramUsedMB);
}

int CountActiveInPools() {
    int active = 0;
    for (int i = 0; i < static_cast<int>(PoolType::COUNT); ++i) {
        const PoolType type = static_cast<PoolType>(i);
        active += gPoolManager.total(type) - gPoolManager.available(type);
    }
    return active;
}

void DrawPoolTable() {
    constexpr int poolCount = static_cast<int>(PoolType::COUNT);
    constexpr int rows = (poolCount + 1) / 2;
    if (!ImGui::BeginTable("##pools", 5, kCompactTableFlags))
        return;
    for (int side = 0; side < 2; ++side) {
        if (side == 1)
            SetupGroupGap();
        ImGui::TableSetupColumn("Pool", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Active / Total", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6.5f);
    }
    NumericHeaderRow(2);
    for (int row = 0; row < rows; ++row) {
        ImGui::TableNextRow();
        for (int side = 0; side < 2; ++side) {
            const int i = row + side * rows;
            if (i >= poolCount)
                continue;
            const PoolType type = static_cast<PoolType>(i);
            const int total = gPoolManager.total(type);
            ImGui::TableSetColumnIndex(side * 3);
            ImGui::TextUnformatted(kPoolNames[i]);
            ImGui::TableSetColumnIndex(side * 3 + 1);
            RightText(std::to_string(total - gPoolManager.available(type)) + " / " + std::to_string(total));
        }
    }
    ImGui::EndTable();
}

void DrawOverviewTab(const std::shared_ptr<DebugQueries>& q) {
    float hp = 0.f, maxHp = 0.f;
    q->qPlayerHp.each([&](const HPComponent& value) {
        hp = value.current;
        maxHp = value.max;
    });
    if (!ImGui::BeginTable("##overview_stats", 3))
        return;
    ImGui::TableSetupColumn("##left", ImGuiTableColumnFlags_WidthStretch);
    SetupGroupGap();
    ImGui::TableSetupColumn("##right", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Text("Player HP: %.1f / %.1f", hp, maxHp);
    ImGui::TableSetColumnIndex(2);
    ImGui::Text("Devtool enemies: %d", CountDevEnemies(q));
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Text("Active in pools: %d", CountActiveInPools());
    ImGui::TableSetColumnIndex(2);
    ImGui::Text("Acquire failures: %d", gPoolManager.acquireFailures());
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Text("Data watcher: %s", gFileWatcher.isActive() ? "ON" : "OFF");
    ImGui::TableSetColumnIndex(2);
    if (gFileWatcher.isActive())
        ImGui::Text("Last file change: %.1fs ago", gFileWatcher.timeSinceLastReload());
    else
        ImGui::TextUnformatted("Last file change: -");
    ImGui::EndTable();
}

void KeyCell(int column, const char* key) {
    ImGui::TableSetColumnIndex(column);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    RightText(key);
    ImGui::PopStyleColor();
}

void SwitchRow(const char* name, bool& value, const char* summary, const char* tooltip, const char* key) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Checkbox(name, &value);
    ImGui::SetItemTooltip("%s", tooltip);
    ImGui::TableSetColumnIndex(1);
    ImGui::TextDisabled("%s", summary);
    KeyCell(3, key);
}

void DrawABTab() {
    if (!ImGui::BeginTable("##ab", 4, kCompactTableFlags))
        return;
    ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 8.5f);
    ImGui::TableSetupColumn("##a", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("##b", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("##key", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.f);
    const bool brute = gSpatialHash.bruteForce();
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted("Broad-phase");
    ImGui::TableSetColumnIndex(1);
    if (ImGui::RadioButton("Spatial hash", !brute))
        gSpatialHash.setBruteForce(false);
    ImGui::TableSetColumnIndex(2);
    if (ImGui::RadioButton("Brute force", brute))
        gSpatialHash.setBruteForce(true);
    KeyCell(3, "F7");
    const bool direct = gPoolManager.directMode();
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted("Allocation");
    ImGui::TableSetColumnIndex(1);
    if (ImGui::RadioButton("Object pool", !direct))
        gPoolManager.setDirectMode(false);
    ImGui::TableSetColumnIndex(2);
    if (ImGui::RadioButton("Direct", direct))
        gPoolManager.setDirectMode(true);
    ImGui::SetItemTooltip("Create and destroy entities instead of reusing them. Capacity stays the same.");
    KeyCell(3, "F8");
    SwitchRow("Hold fire", gDevToolHoldFire, "No player shots",
              "Weapons and on-kill bursts stop. Cooldowns wait, so firing resumes on the old cadence.", "Ctrl+F7");
    SwitchRow("Stop director", gDevToolStopDirector, "No new spawns",
              "Stops enemy, boss and pickup spawns and the ambient asteroids and black holes. "
              "Enemy and boss abilities still spawn.",
              "Ctrl+F8");
    SwitchRow("Hash grid", gGrid.visible, "Over the world",
              "Shows the hash built in the last world step. Brute force builds no cells.", "F11");
    ImGui::EndTable();
    ImGui::BeginDisabled(!gGrid.visible);
    ImGui::Indent();
    ImGui::Checkbox("Cells", &gGrid.cells);
    ImGui::SameLine();
    ImGui::Checkbox("Heat", &gGrid.heat);
    ImGui::SetItemTooltip("Occupied cells, brighter with more enemies. The number is the enemy count.");
    ImGui::SameLine();
    ImGui::Checkbox("Hitboxes", &gGrid.hitboxes);
    ImGui::SameLine();
    ImGui::Checkbox("Player query", &gGrid.playerQuery);
    ImGui::SetItemTooltip("The contact-damage query around the player: the cells it reads and the enemies it returns.");
    ImGui::Unindent();
    ImGui::EndDisabled();
    if (gGrid.queryCandidates < 0)
        ImGui::TextDisabled("Player query: not drawn");
    else if (gGrid.queryCells < 0)
        ImGui::Text("Player query: %d candidates, every enemy (brute force)", gGrid.queryCandidates);
    else
        ImGui::Text("Player query: %d candidates from %d cells", gGrid.queryCandidates, gGrid.queryCells);
    ImGui::Text("Active enemies %d, unchanged for %.1f s", gDebugUiState.sceneEnemies,
                GetTime() - gDebugUiState.sceneSince);
    ImGui::SetItemTooltip("With hold fire and stop director on, this number stays fixed for A/B runs.");
}

void DrawSpawnTab(flecs::world& world, const std::shared_ptr<DebugQueries>& q) {
    const ImVec2 cell = GridCell(2);
    ImGui::SetNextItemWidth(cell.x);
    ImGui::Combo("##enemy_type", &gDebugUiState.enemyType, kEnemyLabels, kEnemyTypeCount);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(cell.x - ImGui::CalcTextSize("Amount").x - ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::InputInt("Amount", &gDebugUiState.enemyCount);
    gDebugUiState.enemyCount = std::clamp(gDebugUiState.enemyCount, 1, kMaxDebugEnemyBatch);

    ImGui::BeginDisabled(!Can(DevCommand::Spawn));
    if (ImGui::Button("Spawn selected", cell))
        SpawnDebugEnemies(q);
    ImGui::SameLine();
    if (ImGui::Button("Despawn selected", cell))
        DespawnDebugEnemies(q);
    ImGui::SetItemTooltip("Only affects active enemies spawned by this devtool.");

    ImGui::SeparatorText("Boss, hazards, pickups");
    ImGui::SetNextItemWidth(cell.x);
    ImGui::SliderInt("##boss_threat", &gDebugUiState.bossThreat, 1, kMaxBossThreat, "Threat %d");
    ImGui::SameLine();
    if (ImGui::Button("Spawn boss", cell))
        gSpawnDirector.spawnBossForDebug(gDebugUiState.bossThreat);
    ImGui::SetItemTooltip("Skills, HP and size follow the chosen threat level. F4 uses the current one.");
    const ImVec2 third = GridCell(3);
    if (ImGui::Button("Asteroid", third))
        SpawnHazard(world, DevHazard::Asteroid);
    ImGui::SameLine();
    if (ImGui::Button("Black hole", third))
        SpawnHazard(world, DevHazard::BlackHole);
    ImGui::SameLine();
    if (ImGui::Button("Mine", third))
        SpawnHazard(world, DevHazard::Mine);
    if (ImGui::Button("Health pickup", third))
        SpawnPickup(PoolType::HealthPickup);
    ImGui::SameLine();
    if (ImGui::Button("Magnet", third))
        SpawnPickup(PoolType::MagnetBoost);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    ImGui::SetItemTooltip("Collector has no direct spawn: it comes from a boss at half HP.");

    ImGui::SeparatorText(gDevToolStopDirector ? "Director (stopped)" : "Director");
    const auto& director = gSpawnDirector.diagnostics();
    constexpr const char* waitNames[] = {"none",  "empty pool",    "saving",    "cadence",
                                         "crowd", "pressure/rest", "placement", "entity pool"};
    ImGui::Text("Threat %d   budget %.2f   pressure %.1f", gSpawnDirector.threatLevel(), director.budget,
                director.pressure);
    ImGui::Text("Pending: %s (%.0f)   age %.1fs   %s", director.pendingId.empty() ? "-" : director.pendingId.c_str(),
                director.pendingCost, director.pendingAge, waitNames[static_cast<int>(director.wait)]);
    ImGui::Text("Selected %llu   spawned %llu   canceled %llu   pool failures %llu",
                static_cast<unsigned long long>(director.selected), static_cast<unsigned long long>(director.spawned),
                static_cast<unsigned long long>(director.canceled),
                static_cast<unsigned long long>(director.poolFailures));

    const auto counts = CountEnemyTypes(q->qEnemySprites);
    const auto devCounts = CountEnemyTypes(q->qDevEnemySprites);
    constexpr int rows = (kEnemyRowCount + 1) / 2;
    if (!ImGui::BeginTable("##enemy_counts", 7, kCompactTableFlags))
        return;
    for (int side = 0; side < 2; ++side) {
        if (side == 1)
            SetupGroupGap();
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Active", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 3.f);
        ImGui::TableSetupColumn("DevTool", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 3.5f);
    }
    NumericHeaderRow(3);
    for (int row = 0; row < rows; ++row) {
        ImGui::TableNextRow();
        for (int side = 0; side < 2; ++side) {
            const int i = row + side * rows;
            if (i >= kEnemyRowCount)
                continue;
            ImGui::TableSetColumnIndex(side * 4);
            ImGui::TextUnformatted(kEnemyLabels[i]);
            ImGui::TableSetColumnIndex(side * 4 + 1);
            RightText(std::to_string(counts[i]));
            ImGui::TableSetColumnIndex(side * 4 + 2);
            RightText(i < kEnemyTypeCount ? std::to_string(devCounts[i]) : "-");
        }
    }
    ImGui::EndTable();
}

// Same order as ModifyWeapon and the Ctrl / Shift + number keys.
void DrawWeaponTable(flecs::world& world, const PlayerWeapons& weapons, bool canEdit) {
    std::vector<const WeaponDef*> bases;
    for (const WeaponDef& w : gDataRegistry.getAllWeapons())
        if (w.id < 20)
            bases.push_back(&w);
    const int count = static_cast<int>(bases.size());
    const int rows = (count + 1) / 2;
    if (!ImGui::BeginTable("##weapon_controls", 9, kCompactTableFlags))
        return;
    const float buttonWidth = ImGui::GetFontSize() * 1.3f;
    for (int side = 0; side < 2; ++side) {
        if (side == 1)
            SetupGroupGap();
        ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##minus", ImGuiTableColumnFlags_WidthFixed, buttonWidth);
        ImGui::TableSetupColumn("##held", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 1.6f);
        ImGui::TableSetupColumn("##plus", ImGuiTableColumnFlags_WidthFixed, buttonWidth);
    }
    for (int row = 0; row < rows; ++row) {
        ImGui::TableNextRow();
        for (int side = 0; side < 2; ++side) {
            const int i = row + side * rows;
            if (i >= count)
                continue;
            const WeaponDef& def = *bases[i];
            int copies = 0;
            bool ultimate = false;
            for (int s = 0; s < weapons.count; ++s) {
                const WeaponInstance& slot = weapons.slots[s];
                ultimate |= slot.isUltimate && slot.defId == def.ultimateDefId;
                copies += !slot.isUltimate && slot.defId == def.id ? 1 : 0;
            }
            const std::string held = ultimate ? (copies > 0 ? "U+" + std::to_string(copies) : "U")
                                              : std::to_string(copies);
            ImGui::PushID(1000 + i);
            ImGui::TableSetColumnIndex(side * 5);
            ImGui::Text("%d  %s", (i + 1) % 10, WeaponDisplayName(def.name).c_str());
            ImGui::TableSetColumnIndex(side * 5 + 1);
            ImGui::BeginDisabled(!canEdit || (copies == 0 && !ultimate));
            if (ImGui::SmallButton("-"))
                ModifyWeapon(world, i, false);
            ImGui::EndDisabled();
            ImGui::TableSetColumnIndex(side * 5 + 2);
            RightText(held, .5f);
            ImGui::TableSetColumnIndex(side * 5 + 3);
            ImGui::BeginDisabled(!canEdit || weapons.count >= kMaxWeaponSlots);
            if (ImGui::SmallButton("+"))
                ModifyWeapon(world, i, true);
            ImGui::EndDisabled();
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

void DrawLoadoutTab(flecs::world& world, const std::shared_ptr<DebugQueries>& q) {
    const bool hasPlayer = q->qPlayerState.count() > 0;
    const bool canEdit = hasPlayer && Can(DevCommand::EditLoadout);
    if (!hasPlayer)
        ImGui::TextDisabled("No active player.");

    PlayerWeapons weapons{};
    PlayerUpgrades upgrades{};
    q->qPlayerState.each([&](const PlayerWeapons& held, const PlayerUpgrades& value, const GameStats&) {
        weapons = held;
        upgrades = value;
    });
    int totalStacks = 0;
    for (int stack : upgrades.stacks)
        totalStacks += stack;

    ImGui::SeparatorText("Weapons");
    DrawWeaponTable(world, weapons, canEdit);
    ImGui::SeparatorText("Upgrades");
    constexpr int rows = (kUpgradeCount + 1) / 2;
    if (!ImGui::BeginTable("##upgrade_controls", 9, kCompactTableFlags))
        return;
    const float buttonWidth = ImGui::GetFontSize() * 1.3f;
    for (int side = 0; side < 2; ++side) {
        if (side == 1)
            SetupGroupGap();
        ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##minus", ImGuiTableColumnFlags_WidthFixed, buttonWidth);
        ImGui::TableSetupColumn("##stack", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 1.6f);
        ImGui::TableSetupColumn("##plus", ImGuiTableColumnFlags_WidthFixed, buttonWidth);
    }
    for (int row = 0; row < rows; ++row) {
        ImGui::TableNextRow();
        for (int side = 0; side < 2; ++side) {
            const int i = row + side * rows;
            if (i >= kUpgradeCount) {
                ImGui::TableSetColumnIndex(side * 5);
                ImGui::TextDisabled("Total stacks: %d", totalStacks);
                continue;
            }
            const int stack = upgrades.stacks[i];
            ImGui::PushID(i);
            ImGui::TableSetColumnIndex(side * 5);
            ImGui::TextUnformatted(kUpgradeDefs[i].name);
            ImGui::TableSetColumnIndex(side * 5 + 1);
            ImGui::BeginDisabled(!canEdit || stack <= 0);
            if (ImGui::SmallButton("-"))
                ModifyUpgrade(world, i, -1);
            ImGui::EndDisabled();
            ImGui::TableSetColumnIndex(side * 5 + 2);
            RightText(kUpgradeDefs[i].isOneTime ? std::to_string(stack) + "/1" : std::to_string(stack), .5f);
            ImGui::TableSetColumnIndex(side * 5 + 3);
            ImGui::BeginDisabled(!canEdit || !CanAddUpgradeStack(static_cast<UpgradeID>(i), upgrades));
            if (ImGui::SmallButton("+"))
                ModifyUpgrade(world, i, 1);
            ImGui::EndDisabled();
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

void DrawQuickActions(flecs::world& world) {
    const ImVec2 cell = GridCell(3);
    if (CommandButton("F1 Weapon set", DevCommand::Spawn, cell))
        SpawnPickupSet(world);
    ImGui::SameLine();
    if (CommandButton("F2 +50 XP", DevCommand::EditLoadout, cell))
        AddPlayerXP(world);
    ImGui::SameLine();
    if (CommandButton("F3 Reload save", DevCommand::ReloadProgression, cell))
        ReloadLocalProgression(world);
    if (CommandButton("F4 Spawn Boss", DevCommand::Spawn, cell))
        SpawnBoss();
    ImGui::SameLine();
    const std::string invLabel = gDevToolPlayerInvincible ? "F5 Invincible: ON" : "F5 Invincible: OFF";
    if (ImGui::Button(invLabel.c_str(), cell))
        gDevToolPlayerInvincible = !gDevToolPlayerInvincible;
    ImGui::SameLine();
    const std::string timeWarpLabel = "F6 Time Warp: " + std::to_string(static_cast<int>(gDebugTimeScale)) + "x";
    if (ImGui::Button(timeWarpLabel.c_str(), cell))
        CycleDebugTimeScale();
}

void RecordFrameTime() {
    gPerf.frameMs[gPerf.frameCursor] = GetFrameTime() * 1000.f;
    gPerf.frameCursor = (gPerf.frameCursor + 1) % kFrameHistory;
    gPerf.frameCount = std::min(gPerf.frameCount + 1, kFrameHistory);
}

void ReadPerfCounters(flecs::world& world) {
    const int64_t step = ecs_get_world_info(world)->frame_count_total;
    if (step > gPerf.lastStep) {
        const uint64_t total = gSpatialHash.candidatesTotal();
        gPerf.candidates = (total - gPerf.lastCandidatesTotal) / static_cast<uint64_t>(step - gPerf.lastStep);
        gPerf.lastCandidatesTotal = total;
        gPerf.lastStep = step;
    }
    gPerf.cells = gSpatialHash.cellStats();
    gPerf.entities = ecs_get_entities(world).alive_count;
    gPerf.archetypes = ecs_get_world_info(world)->table_count;
}

void SamplePerf(flecs::world& world) {
    const double now = GetTime();
    if (!gPerf.systems.active()) {
        gPerf.systems.setActive(world, true);
        gPerf.lastSample = now;
        gPerf.lastCreated = gPoolManager.directCreated();
        gPerf.lastDestroyed = gPoolManager.directDestroyed();
        gPerf.createdPerSec = gPerf.destroyedPerSec = 0.f;
        gPerf.lastCandidatesTotal = gSpatialHash.candidatesTotal();
        gPerf.lastStep = ecs_get_world_info(world)->frame_count_total;
        gPerf.candidates = 0;
        ReadPerfCounters(world);
        return;
    }
    const double elapsed = now - gPerf.lastSample;
    if (elapsed < kPerfSamplePeriod)
        return;
    gPerf.lastSample = now;
    gPerf.systems.sample(world);
    ReadPerfCounters(world);
    gPerf.createdPerSec = static_cast<float>((gPoolManager.directCreated() - gPerf.lastCreated) / elapsed);
    gPerf.destroyedPerSec = static_cast<float>((gPoolManager.directDestroyed() - gPerf.lastDestroyed) / elapsed);
    gPerf.lastCreated = gPoolManager.directCreated();
    gPerf.lastDestroyed = gPoolManager.directDestroyed();
}

void DrawFrameGraph() {
    float sum = 0.f, peak = 0.f;
    for (int i = 0; i < gPerf.frameCount; ++i) {
        sum += gPerf.frameMs[i];
        peak = std::max(peak, gPerf.frameMs[i]);
    }
    char overlay[48];
    std::snprintf(overlay, sizeof(overlay), "avg %.2f   max %.2f ms", sum / std::max(gPerf.frameCount, 1), peak);
    // Until the ring is full its oldest sample is at index 0.
    const int oldest = gPerf.frameCount < kFrameHistory ? 0 : gPerf.frameCursor;
    ImGui::PlotLines("##frame_ms", gPerf.frameMs.data(), gPerf.frameCount, oldest, overlay, 0.f,
                     std::max(peak * 1.15f, 20.f), {ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 3.2f});
}

void MetricCell(int column, const char* label, const std::string& value) {
    ImGui::TableSetColumnIndex(column);
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(column + 1);
    RightText(value);
}

void DrawHashMetrics() {
    if (!ImGui::BeginTable("##hash_metrics", 5, kCompactTableFlags))
        return;
    for (int side = 0; side < 2; ++side) {
        if (side == 1)
            SetupGroupGap();
        ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 5.f);
    }
    const bool brute = gSpatialHash.bruteForce();
    char collisionMs[24];
    std::snprintf(collisionMs, sizeof(collisionMs), "%.2f ms", gPerf.systems.collisionMs());
    ImGui::TableNextRow();
    MetricCell(0, "Candidate pairs", std::to_string(gPerf.candidates));
    ImGui::SetItemTooltip("Entities returned by all broad-phase queries, mean per world step over 0.25 s.");
    MetricCell(3, "Active cells", brute ? "-" : std::to_string(gPerf.cells.activeCells));
    ImGui::TableNextRow();
    MetricCell(0, "Collision time", collisionMs);
    ImGui::SetItemTooltip("Hash rebuild, crowd separation and bullet hits: the highlighted systems below.");
    MetricCell(3, "Max per cell", brute ? "-" : std::to_string(gPerf.cells.maxEntities));
    ImGui::EndTable();
}

void DrawSystemTable() {
    const ImVec2 size{0.f, ImGui::GetTextLineHeightWithSpacing() * (kSystemTableRows + 1)};
    if (!ImGui::BeginTable("##systems", 2, kCompactTableFlags | ImGuiTableFlags_ScrollY, size))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("System", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("ms / step", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.5f);
    NumericHeaderRow(2);
    for (const SystemTimeRow& row : gPerf.systems.rows()) {
        char ms[16];
        std::snprintf(ms, sizeof(ms), "%.3f", row.msPerStep);
        ImGui::TableNextRow();
        if (row.collision)
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.f, .8f, .3f, 1.f});
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(row.name.c_str());
        ImGui::TableSetColumnIndex(1);
        RightText(ms);
        if (row.collision)
            ImGui::PopStyleColor();
    }
    ImGui::EndTable();
}

void DrawPerfTab(flecs::world& world) {
    SamplePerf(world);

    bool vsync = IsWindowState(FLAG_VSYNC_HINT);
    if (ImGui::Checkbox("VSync", &vsync)) {
        if (vsync)
            SetWindowState(FLAG_VSYNC_HINT);
        else
            ClearWindowState(FLAG_VSYNC_HINT);
    }
    ImGui::SetItemTooltip("Off also removes the FPS cap: the game has no other frame limiter.");
    ImGui::SameLine();
    bool trails = !gDevToolEngineTrailOff;
    if (ImGui::Checkbox("Engine trails", &trails))
        gDevToolEngineTrailOff = !trails;
    ImGui::SetItemTooltip("Off: no plumes behind ships and no embers, to measure what they cost.");
    ImGui::SameLine();
    RightText(std::string("Broad-phase: ") + (gSpatialHash.bruteForce() ? "Brute force" : "Hash") +
              "   Allocation: " + (gPoolManager.directMode() ? "Direct" : "Pool"));
    DrawFrameGraph();

    ImGui::SeparatorText("Spatial hash");
    DrawHashMetrics();

    ImGui::SeparatorText("Pools");
    DrawPoolTable();
    ImGui::Text("VFX cues: %d / %d", VfxCueSize(), kVfxCueCapacity);
    ImGui::Text("Trail embers: %d / %d", CountLiveTrailPuffs(WorldVisualTime()), kTrailPuffCapacity);
    ImGui::Text("Acquire failures %d   Created/s %.0f   Destroyed/s %.0f", gPoolManager.acquireFailures(),
                gPerf.createdPerSec, gPerf.destroyedPerSec);

    ImGui::SeparatorText("ECS");
    ImGui::Text("%d entities, %d archetypes", gPerf.entities, gPerf.archetypes);
    ImGui::SetItemTooltip("Entities include idle pooled entities.");
    DrawSystemTable();
}

void DrawDebugPanel(flecs::world& world, const std::shared_ptr<DebugQueries>& q) {
    const UiLayout layout = UiLayout::FromClientSize(GetScreenWidth(), GetScreenHeight());
    ImGui::SetNextWindowPos({layout.center().x, layout.center().y}, ImGuiCond_FirstUseEver, {0.5f, 0.5f});
    // Same width on every tab, so switching tabs only changes the height.
    const float width = ImGui::GetFontSize() * kPanelFontScale * kPanelWidthEm;
    ImGui::SetNextWindowSize({width, 0.f}, ImGuiCond_Always);

    bool open = gDebugOverlayVisible;
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{0.06f, 0.08f, 0.10f, 0.80f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.04f, 0.05f, 0.07f, 0.55f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {style.WindowPadding.x * .5f, style.WindowPadding.y * .5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {style.FramePadding.x * .6f, style.FramePadding.y * .4f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {style.ItemSpacing.x * .6f, style.ItemSpacing.y * .45f});
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {style.CellPadding.x * .7f, style.CellPadding.y * .5f});
    bool perfTabOpen = false;
    const bool expanded = ImGui::Begin("SpaceVivor DevTool", &open, kPanelFlags);
    // The full-screen menu canvas would cover the panel. Open popups and modals must stay above it.
    if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    if (expanded) {
        ImGui::SetWindowFontScale(kPanelFontScale);
        DrawPerfBar();
        DrawQuickActions(world);
        if (ImGui::BeginTabBar("##devtool_tabs")) {
            if (ImGui::BeginTabItem("Perf")) {
                perfTabOpen = true;
                DrawPerfTab(world);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("A/B")) {
                DrawABTab();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Spawn")) {
                DrawSpawnTab(world, q);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Loadout")) {
                DrawLoadoutTab(world, q);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Overview")) {
                DrawOverviewTab(q);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::Separator();
        // The status replaces the hint, so a message never changes the window height.
        if (GetTime() < gDebugUiState.statusUntil)
            ImGui::TextColored({1.f, .8f, .3f, 1.f}, "%s", gDebugUiState.status.c_str());
        else
            ImGui::TextDisabled("Ctrl / Shift + 1..8: add / remove weapon (Arsenal order)");
    }
    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
    gDebugOverlayVisible = open;
    if (!perfTabOpen)
        gPerf.systems.setActive(world, false);
}

ImU32 HeatColor(float t) {
    const float r = .2f + .8f * t, g = .75f - .4f * t, b = 1.f - .8f * t;
    return ImGui::GetColorU32(ImVec4{r, g, b, .12f + .38f * t});
}

// Background draw list: above the game frame, below every ImGui window, so the game render path is untouched.
void DrawHashGrid(flecs::world& world, const std::shared_ptr<DebugQueries>& q) {
    gGrid.queryCandidates = -1;
    const DevContext context = gDebugUiState.context;
    if (!gGrid.visible || !gCameraState.initialized || context == DevContext::Menu || context == DevContext::Result)
        return;
    const Rectangle viewport = CameraRenderViewport(gCameraState, GetScreenWidth(), GetScreenHeight());
    if (viewport.width <= 0.f || viewport.height <= 0.f)
        return;

    const Camera2D& camera = gCameraState.camera;
    const float scale = viewport.width / static_cast<float>(gCameraState.baseWidth);
    const float pixelsPerUnit = camera.zoom * scale;
    const auto toScreen = [&](float x, float y) {
        const Vector2 p = GetWorldToScreen2D({x, y}, camera);
        return ImVec2{viewport.x + p.x * scale, viewport.y + p.y * scale};
    };
    const Vector2 lo = GetScreenToWorld2D({0.f, 0.f}, camera);
    const Vector2 hi = GetScreenToWorld2D(
        {static_cast<float>(gCameraState.baseWidth), static_cast<float>(gCameraState.baseHeight)}, camera);
    const float cellSize = gSpatialHash.cellSize();
    const auto toCell = [cellSize](float v) { return static_cast<int>(std::floor(v / cellSize)); };
    const int cx0 = toCell(lo.x), cx1 = toCell(hi.x), cy0 = toCell(lo.y), cy1 = toCell(hi.y);
    const bool brute = gSpatialHash.bruteForce();

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({viewport.x, viewport.y}, {viewport.x + viewport.width, viewport.y + viewport.height});

    if (gGrid.heat) {
        static std::vector<SpatialHash::CellCount> cells;
        gSpatialHash.cellCounts(cells);
        int peak = 1;
        for (const SpatialHash::CellCount& cell : cells)
            peak = std::max(peak, cell.count);
        const bool labels = cellSize * pixelsPerUnit >= ImGui::GetFontSize() * 2.f;
        for (const SpatialHash::CellCount& cell : cells) {
            if (cell.cx < cx0 || cell.cx > cx1 || cell.cy < cy0 || cell.cy > cy1)
                continue;
            const ImVec2 a = toScreen(cell.cx * cellSize, cell.cy * cellSize);
            const ImVec2 b = toScreen((cell.cx + 1) * cellSize, (cell.cy + 1) * cellSize);
            draw->AddRectFilled(a, b, HeatColor(static_cast<float>(cell.count) / static_cast<float>(peak)));
            if (labels) {
                char text[12];
                std::snprintf(text, sizeof(text), "%d", cell.count);
                draw->AddText({a.x + 3.f, a.y + 2.f}, IM_COL32(255, 255, 255, 200), text);
            }
        }
    }
    if (gGrid.cells && !brute) {
        const ImU32 line = IM_COL32(120, 200, 255, 70);
        for (int cx = cx0; cx <= cx1 + 1; ++cx)
            draw->AddLine(toScreen(cx * cellSize, lo.y), toScreen(cx * cellSize, hi.y), line);
        for (int cy = cy0; cy <= cy1 + 1; ++cy)
            draw->AddLine(toScreen(lo.x, cy * cellSize), toScreen(hi.x, cy * cellSize), line);
    }
    if (gGrid.hitboxes) {
        q->qHashed.each([&](const TransformComponent& t, const HitboxComponent& hb) {
            if (t.x + hb.radius < lo.x || t.x - hb.radius > hi.x || t.y + hb.radius < lo.y || t.y - hb.radius > hi.y)
                return;
            draw->AddCircle(toScreen(t.x, t.y), hb.radius * pixelsPerUnit, IM_COL32(110, 255, 160, 170));
        });
    }
    if (gGrid.playerQuery) {
        const ImU32 queryColor = IM_COL32(255, 210, 70, 230);
        static std::vector<flecs::entity_t> found;
        q->qPlayerBody.each([&](const TransformComponent& t, const HitboxComponent& hb) {
            // Same call as the contact-damage tick in combat_system.cpp.
            const float radius =
                EffectivePlayerHitboxRadius(hb.radius) + gDataRegistry.getContactDamage().queryRadiusExtra;
            found.clear();
            gSpatialHash.queryUncounted(t.x, t.y, radius, found);
            gGrid.queryCandidates = static_cast<int>(found.size());
            gGrid.queryCells = -1;
            if (!brute) {
                const int x0 = toCell(t.x - radius), x1 = toCell(t.x + radius);
                const int y0 = toCell(t.y - radius), y1 = toCell(t.y + radius);
                gGrid.queryCells = (x1 - x0 + 1) * (y1 - y0 + 1);
                draw->AddRect(toScreen(x0 * cellSize, y0 * cellSize), toScreen((x1 + 1) * cellSize, (y1 + 1) * cellSize),
                              queryColor, 0.f, 0, 2.f);
            }
            draw->AddCircle(toScreen(t.x, t.y), radius * pixelsPerUnit, queryColor, 0, 1.5f);
            for (flecs::entity_t id : found) {
                const flecs::entity e(world, id);
                if (!e.is_alive())
                    continue;
                const TransformComponent* et = e.try_get<TransformComponent>();
                const HitboxComponent* eh = e.try_get<HitboxComponent>();
                if (et && eh)
                    draw->AddCircle(toScreen(et->x, et->y), eh->radius * pixelsPerUnit + 1.f, IM_COL32(255, 210, 70, 140));
            }
        });
    }
    draw->PopClipRect();
}

void RenderDebugContents(flecs::world& world, const std::shared_ptr<DebugQueries>& q) {
    if (!q)
        return;

    bool deathTriggered = false;
    q->qResultState.each([&](const ResultScreenState& rs) { deathTriggered |= rs.triggered; });
    gDebugUiState.context = ResolveDevContext(gGameState.getState(), gUpgradeHUDIsActive, deathTriggered);

    if (IsKeyPressed(KEY_F9))
        gDebugOverlayVisible = !gDebugOverlayVisible;

    ProcessShortcuts(world);
    RecordFrameTime();
    DrawHashGrid(world, q);
    if (gDebugOverlayVisible) {
        const int enemies = static_cast<int>(q->qEnemySprites.count());
        if (enemies != gDebugUiState.sceneEnemies) {
            gDebugUiState.sceneEnemies = enemies;
            gDebugUiState.sceneSince = GetTime();
        }
        DrawDebugPanel(world, q);
    }
    else {
        gPerf.systems.setActive(world, false);
        gDebugUiState.sceneEnemies = -1; // restart the count on the next open
    }
}

} // namespace

void RegisterDebugSystem(flecs::world& world) {
    gDebugQueries = std::make_shared<DebugQueries>();
    gDebugQueries->qPlayerHp = world.query_builder<const HPComponent>().with<PlayerTag>().with<ActiveTag>().build();
    gDebugQueries->qEnemySprites =
        world.query_builder<const SpriteComponent>().with<EnemyTag>().with<ActiveTag>().without<DeadTag>().build();
    gDebugQueries->qDevEnemySprites = world.query_builder<const SpriteComponent>()
                                          .with<EnemyTag>()
                                          .with<ActiveTag>()
                                          .with<DevToolSpawnTag>()
                                          .without<DeadTag>()
                                          .build();
    gDebugQueries->qResultState = world.query_builder<const ResultScreenState>().with<PlayerTag>().build();
    gDebugQueries->qPlayerState =
        world.query_builder<PlayerWeapons, PlayerUpgrades, GameStats>().with<PlayerTag>().with<ActiveTag>().build();
    gDebugQueries->qHashed = world.query_builder<const TransformComponent, const HitboxComponent>()
                                 .with<EnemyTag>()
                                 .with<ActiveTag>()
                                 .build();
    gDebugQueries->qPlayerBody = world.query_builder<const TransformComponent, const HitboxComponent>()
                                     .with<PlayerTag>()
                                     .with<ActiveTag>()
                                     .build();
}

void RenderDebugOverlay(flecs::world& world) {
    RenderDebugContents(world, gDebugQueries);
}

bool IsDebugOverlayVisible() {
    return gDebugOverlayVisible;
}

float GetDebugTimeScale() {
    return gDebugTimeScale;
}

void ShutdownDebugOverlay() {
    gDebugOverlayVisible = false;
    gDevToolPlayerInvincible = false;
    gDevToolHoldFire = false;
    gDevToolStopDirector = false;
    gDebugTimeScale = kDebugTimeScales.front();
    gPerf = PerfState{};
    gGrid = HashGridOverlay{};
    gDebugQueries.reset();
}

#else

void RegisterDebugSystem(flecs::world&) {}
void RenderDebugOverlay(flecs::world&) {}
bool IsDebugOverlayVisible() {
    return false;
}
void ShutdownDebugOverlay() {}

#endif // SPACEVIVOR_DEVTOOL
