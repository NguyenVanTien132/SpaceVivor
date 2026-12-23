#include "dev_autoplay.hpp"

#include "dev_capture.hpp"
#include "main_reset.hpp"

#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "input/input_manager.hpp"
#include "systems/upgrade_hud_system.hpp"
#include "ui/game_state.hpp"
#include "ui/imgui_main_menu.hpp"

#include <raylib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <set>
#include <string>

namespace {
namespace fs = std::filesystem;

struct Queries {
    flecs::query<const TransformComponent, const HPComponent, const DashState> player;
    flecs::query<const TransformComponent> enemy, enemyBullet, gem, weapon, health, boss;
};

bool gActive = false;
bool gQuit = false;
int gSteps = 1;
float gMaxSeconds = 240.f;
std::unique_ptr<Queries> gQ;
std::set<std::string> gShots;
int gMenuFrames = 0, gUpgradeFrames = 0, gResultFrames = 0, gCardCounter = 0;
float gRunTime = 0.f, gBossTime = 0.f;
const fs::path kSave = "save", kSaveBackup = "out/autoplay-save-backup";
// True once this run has copied save/, or has seen that there is none to copy.
bool gSaveBackedUp = false;

// Called on the first tick, not from DevAutoplayInit: startup moves the working directory
// to the folder that holds data/, and both paths must resolve against that folder.
void BackupSave() {
    std::error_code ec;
    fs::remove_all(kSaveBackup, ec);
    fs::create_directories(kSaveBackup.parent_path(), ec);
    if (fs::exists(kSave))
        fs::copy(kSave, kSaveBackup, fs::copy_options::recursive, ec);
    // No backup folder is correct only when there was no save/ to copy.
    gSaveBackedUp = !ec && fs::exists(kSaveBackup) == fs::exists(kSave);
    if (!gSaveBackedUp)
        TraceLog(LOG_WARNING, "[Autoplay] save/ backup failed; save/ will be left as the run writes it");
}

void Shot(const char* tag) {
    if (!gShots.insert(tag).second)
        return;
    static std::string name;
    name = std::string("auto-") + tag;
    DevCaptureRequest(name.c_str());
    TraceLog(LOG_INFO, "[Autoplay] shot %s (t=%.0fs)", tag, gRunTime);
}

void Hold(VirtualAction a) {
    gInputManager.inject(a, true, false);
}
void Press(VirtualAction a) {
    gInputManager.inject(a, true, true);
}

struct Vec {
    float x = 0, y = 0;
};

void Add(Vec& f, float dx, float dy, float d, float w) {
    if (d < 1e-3f)
        return;
    f.x += dx / d * w;
    f.y += dy / d * w;
}

float Dist(float dx, float dy) {
    return std::sqrt(dx * dx + dy * dy);
}

void Play() {
    Queries& q = *gQ;
    float px = 0, py = 0, hpRatio = 1.f;
    bool dashReady = false, dashActive = false, havePlayer = false;
    q.player.each([&](const TransformComponent& t, const HPComponent& hp, const DashState& d) {
        px = t.x;
        py = t.y;
        hpRatio = hp.max > 0 ? hp.current / hp.max : 1.f;
        dashReady = d.cooldownTimer <= 0.f && !d.isActive;
        dashActive = d.isActive;
        havePlayer = true;
    });
    if (!havePlayer)
        return;

    gRunTime += GetFrameTime() * static_cast<float>(gSteps);
    const int enemies = q.enemy.count();
    gBossTime = q.boss.count() > 0 ? gBossTime + GetFrameTime() * static_cast<float>(gSteps) : 0.f;

    if (gUpgradeHUDIsActive) {
        if (++gUpgradeFrames == 25)
            Shot("upgrade");
        if (gUpgradeFrames > 50 && gUpgradeFrames % 20 == 0) {
            const VirtualAction cards[] = {VirtualAction::SelectCard1, VirtualAction::SelectCard2,
                                           VirtualAction::SelectCard3};
            Press(cards[gCardCounter++ % 3]);
        }
        return;
    }
    gUpgradeFrames = 0;

    if (gRunTime > 6.f)
        Shot("early");
    if (enemies >= 50)
        Shot("swarm");
    if (gBossTime > 3.f)
        Shot("boss");
    if (hpRatio < .3f && hpRatio > 0.f)
        Shot("lowhp");
    if (dashActive)
        Shot("dash");

    // Past the time budget the bot stops dodging and charges enemies to reach the result screen.
    const bool dieMode = gRunTime > gMaxSeconds;
    Vec f;
    float nearestEnemy = 1e9f, nearestDx = 0, nearestDy = 0, danger = 1e9f;
    q.enemy.each([&](const TransformComponent& e) {
        const float dx = px - e.x, dy = py - e.y, d = Dist(dx, dy);
        if (d < nearestEnemy) {
            nearestEnemy = d;
            nearestDx = dx;
            nearestDy = dy;
        }
        danger = std::min(danger, d);
        if (d < 320.f) {
            const float w = 1.f - d / 320.f;
            Add(f, dx, dy, d, w * w * 2.f);
        }
    });
    q.enemyBullet.each([&](const TransformComponent& b) {
        const float dx = px - b.x, dy = py - b.y, d = Dist(dx, dy);
        danger = std::min(danger, d);
        if (d < 220.f) {
            const float w = 1.f - d / 220.f;
            Add(f, dx, dy, d, w * w * 4.f);
        }
    });
    if (dieMode) {
        f = {};
        if (nearestEnemy < 1e8f)
            Add(f, -nearestDx, -nearestDy, nearestEnemy, 1.f);
    } else {
        float best = 700.f;
        Vec toGem;
        q.gem.each([&](const TransformComponent& g) {
            const float dx = g.x - px, dy = g.y - py, d = Dist(dx, dy);
            if (d < best) {
                best = d;
                toGem = {dx / std::max(d, 1.f), dy / std::max(d, 1.f)};
            }
        });
        f.x += toGem.x * .6f;
        f.y += toGem.y * .6f;
        q.weapon.each([&](const TransformComponent& w) {
            const float dx = w.x - px, dy = w.y - py, d = Dist(dx, dy);
            if (d < 1500.f) {
                Add(f, dx, dy, d, 1.6f);
                if (d < 450.f)
                    Shot("weapon");
            }
        });
        if (hpRatio < .7f)
            q.health.each([&](const TransformComponent& h) {
                const float dx = h.x - px, dy = h.y - py, d = Dist(dx, dy);
                if (d < 1200.f)
                    Add(f, dx, dy, d, 1.2f);
            });
        q.boss.each([&](const TransformComponent& b) {
            const float dx = px - b.x, dy = py - b.y, d = Dist(dx, dy);
            if (d < 260.f)
                Add(f, dx, dy, d, 2.f);
            else if (d > 480.f)
                Add(f, -dx, -dy, d, .4f);
            Add(f, -dy, dx, d, .35f); // orbit
        });
        if (dashReady && danger < 70.f)
            Press(VirtualAction::Dash);
    }

    if (f.x < -.3f)
        Hold(VirtualAction::MoveLeft);
    else if (f.x > .3f)
        Hold(VirtualAction::MoveRight);
    if (f.y < -.3f)
        Hold(VirtualAction::MoveUp);
    else if (f.y > .3f)
        Hold(VirtualAction::MoveDown);
}

template <typename Tag> flecs::query<const TransformComponent> ActiveQuery(flecs::world& world) {
    return world.query_builder<const TransformComponent>().with<Tag>().with<ActiveTag>().build();
}
} // namespace

void DevAutoplayInit(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--autoplay")
            gActive = true;
        else if (a == "--autoplay-speed" && i + 1 < argc)
            gSteps = std::clamp(std::atoi(argv[i + 1]), 1, 16);
        else if (a == "--autoplay-seconds" && i + 1 < argc)
            gMaxSeconds = static_cast<float>(std::atof(argv[i + 1]));
    }
}

bool DevAutoplayActive() {
    return gActive;
}

int DevAutoplaySteps() {
    return gActive ? gSteps : 1;
}

bool DevAutoplayWantsQuit() {
    return gQuit;
}

void DevAutoplayTick(flecs::world& world) {
    if (!gActive)
        return;
    if (!gQ) {
        BackupSave();
        gQ = std::make_unique<Queries>();
        gQ->player = world.query_builder<const TransformComponent, const HPComponent, const DashState>()
                         .with<PlayerTag>()
                         .build();
        gQ->enemy = ActiveQuery<EnemyTag>(world);
        gQ->enemyBullet = ActiveQuery<EnemyBulletTag>(world);
        gQ->gem = ActiveQuery<GemTag>(world);
        gQ->weapon = ActiveQuery<WeaponEntityTag>(world);
        gQ->health = ActiveQuery<HealthPickupTag>(world);
        gQ->boss = ActiveQuery<BossTag>(world);
    }
    switch (gGameState.getState()) {
    case GameState::MainMenu:
        ++gMenuFrames;
        if (gMenuFrames == 60)
            Shot("menu");
        if (gMenuFrames == 90) {
            gImGuiMainMenu.hide();
            ResetGameForNewRun(world);
            gGameState.setState(GameState::InGame);
            gRunTime = gBossTime = 0.f;
            gUpgradeFrames = 0;
        }
        break;
    case GameState::InGame:
        Play();
        break;
    case GameState::ResultScreen:
        if (++gResultFrames == 60)
            Shot("result");
        if (gResultFrames > 90)
            gQuit = true;
        break;
    default:
        break;
    }
}

void DevAutoplayReleaseQueries() {
    gQ.reset();
}

void DevAutoplayRestoreSave() {
    // Without this run's own backup, removing save/ would lose it or bring back an older run's copy.
    if (!gSaveBackedUp)
        return;
    std::error_code ec;
    fs::remove_all(kSave, ec);
    if (fs::exists(kSaveBackup))
        fs::copy(kSaveBackup, kSave, fs::copy_options::recursive, ec);
}
