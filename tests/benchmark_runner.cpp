// Report benchmark (design.md section 9). Micro suites run SpatialHash and PoolManager
// on synthetic data. Macro scenes run the real ECS world headless, like spacevivor_balance.
// Every run checks its own results and exits non-zero on a mismatch, so the --quick mode
// doubles as a CTest. Timing runs need a plain Release build.
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/hazards.hpp"
#include "components/input.hpp"
#include "components/meta_progression.hpp"
#include "components/physics.hpp"
#include "components/player_ship.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/transform.hpp"
#include "components/upgrades.hpp"
#include "components/vfx.hpp"
#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "core/spawn_director.hpp"
#include "data/data_registry.hpp"
#include "progression/tech_tree.hpp"
#include "render/camera_state.hpp"
#include "render/sprite_renderer.hpp"
#include "systems/audio_system.hpp"
#include "systems/boss_ability_system.hpp"
#include "systems/bullet_factory.hpp"
#include "systems/bullet_hit_system.hpp"
#include "systems/combat_system.hpp"
#include "systems/upgrade_hud_system.hpp"
#include "systems/devtool_state.hpp"
#include "systems/hazard_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "systems/vfx_system.hpp"
#include "systems/weapon_system.hpp"
#include <algorithm>
#include <deque>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <intrin.h>
#include <iomanip>
#include <iostream>
#include <new>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

// ---- allocation counters: operator new for C++ code, the flecs OS API for flecs (it calls malloc from C) ----
namespace {
bool gCountAllocs = false;
uint64_t gNewCount = 0;
uint64_t gFlecsAllocCount = 0;
ecs_os_api_t gFlecsDefaults{};

void* CountingMalloc(ecs_size_t size) {
    if (gCountAllocs)
        ++gFlecsAllocCount;
    return gFlecsDefaults.malloc_(size);
}
void* CountingCalloc(ecs_size_t size) {
    if (gCountAllocs)
        ++gFlecsAllocCount;
    return gFlecsDefaults.calloc_(size);
}
void* CountingRealloc(void* ptr, ecs_size_t size) {
    if (gCountAllocs)
        ++gFlecsAllocCount;
    return gFlecsDefaults.realloc_(ptr, size);
}

// Must run before the first flecs world: ecs_os_set_api only takes effect once.
void InstallFlecsCounter() {
    ecs_os_set_api_defaults();
    gFlecsDefaults = ecs_os_get_api();
    ecs_os_api_t api = gFlecsDefaults;
    api.malloc_ = CountingMalloc;
    api.calloc_ = CountingCalloc;
    api.realloc_ = CountingRealloc;
    ecs_os_set_api(&api);
}

struct AllocCount {
    uint64_t newCount = 0;
    uint64_t flecsCount = 0;
};
AllocCount ReadAllocs() {
    return {gNewCount, gFlecsAllocCount};
}
} // namespace

void* operator new(std::size_t size) {
    if (gCountAllocs)
        ++gNewCount;
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

// Headless stubs, the same set as spacevivor_balance: no window, input, drawing, panel or audio.
TechTreeBonusState gTechTreeBonuses;
void RegisterInputSystem(flecs::world&) {}
void RegisterRenderSystem(flecs::world&) {}
void RegisterDebugSystem(flecs::world&) {}
void RegisterAudioSystem(flecs::world&) {}
bool IsSpriteLoaded(SpriteType) {
    return false;
}
void EmitAudioEvent(SoundId, float, float, float, uint8_t) {}

namespace {
using Clock = std::chrono::steady_clock;

double NsSince(Clock::time_point start) {
    return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
}

void Require(bool ok, const std::string& message) {
    if (!ok)
        throw std::runtime_error("check failed: " + message);
}

struct Options {
    bool quick = false;
    bool micro = true;
    bool macro = true;
    std::string out;
    uint64_t seed = 1;
    int repeats = 5;
    int warmupFrames = 600; // the crowd pile settles around frame 360-480
    int measureFrames = 600;
};

// ---- meta.csv ----
// First non-empty output line of a shell command ("ver" starts with a blank line).
std::string FirstLine(const char* command) {
    std::string line;
    if (FILE* pipe = _popen(command, "r")) {
        char buffer[512];
        while (line.empty() && std::fgets(buffer, sizeof buffer, pipe)) {
            line = buffer;
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' '))
                line.pop_back();
        }
        _pclose(pipe);
    }
    return line.empty() ? "unknown" : line;
}

std::string CpuName() {
    int regs[12] = {};
    __cpuid(regs, 0x80000002);
    __cpuid(regs + 4, 0x80000003);
    __cpuid(regs + 8, 0x80000004);
    std::string name(reinterpret_cast<const char*>(regs), sizeof regs);
    name = name.c_str();
    const size_t first = name.find_first_not_of(' ');
    return first == std::string::npos ? "unknown" : name.substr(first);
}

const char* BuildType() {
#if !defined(NDEBUG)
    return "Debug";
#elif defined(__SANITIZE_ADDRESS__)
    return "Release+ASan";
#else
    return "Release";
#endif
}

std::string Csv(const std::string& value) {
    return value.find_first_of(",\"") == std::string::npos ? value : "\"" + value + "\"";
}

void WriteMeta(const Options& opt, const std::string& timestamp) {
    std::ofstream f(opt.out + "/meta.csv");
    const std::string commit = FirstLine("git rev-parse HEAD 2>nul");
    const std::string changes = FirstLine("git status --porcelain --untracked-files=no 2>nul");
    const auto row = [&](const char* key, const std::string& value) { f << key << ',' << Csv(value) << '\n'; };
    f << "key,value\n";
    row("commit", commit);
    row("dirty", commit == "unknown" ? "unknown" : (changes == "unknown" ? "false" : "true"));
    row("timestamp", timestamp);
    row("cpu", CpuName());
    row("ram_gb", FirstLine("powershell -NoProfile -Command \"[math]::Round((Get-CimInstance "
                            "Win32_ComputerSystem).TotalPhysicalMemory / 1GB, 1)\" 2>nul"));
    row("os", FirstLine("cmd /c ver 2>nul"));
    // A laptop on battery or on a power-saving plan measures slower, so both go with the run.
    row("power_line", FirstLine("powershell -NoProfile -Command \"Add-Type -AssemblyName System.Windows.Forms; "
                                "[System.Windows.Forms.SystemInformation]::PowerStatus.PowerLineStatus\" 2>nul"));
    row("power_plan", FirstLine("powercfg /getactivescheme 2>nul"));
    row("compiler", "MSVC " + std::to_string(_MSC_FULL_VER));
    row("build_type", BuildType());
    row("flecs_version", std::to_string(FLECS_VERSION_MAJOR) + "." + std::to_string(FLECS_VERSION_MINOR) + "." +
                             std::to_string(FLECS_VERSION_PATCH));
    row("seed", std::to_string(opt.seed));
    row("repeats", std::to_string(opt.repeats));
    row("warmup_frames", std::to_string(opt.warmupFrames));
    row("measure_frames", std::to_string(opt.measureFrames));
}

// ---- micro: spatial hash ----
constexpr float kMinRadius = 12.f;
constexpr float kMaxRadius = 24.f;
// One body per kSpacing x kSpacing on average, so the hash sees the same density at every N.
constexpr float kSpacing = 64.f;

struct Body {
    float x, y, r;
};

// Cluster: three in four bodies crowd a Gaussian around the player at the origin, the rest
// are uniform. Both shapes scale with sqrt(N), so only the count changes between N.
std::vector<Body> MakeBodies(int n, bool cluster, uint64_t seed) {
    std::mt19937_64 rng(seed * 0x9E3779B97F4A7C15ULL + static_cast<uint64_t>(n) * 2 + (cluster ? 1 : 0));
    const float half = std::sqrt(static_cast<float>(n)) * kSpacing * 0.5f;
    std::uniform_real_distribution<float> uniform(-half, half);
    std::uniform_real_distribution<float> radius(kMinRadius, kMaxRadius);
    std::normal_distribution<float> crowd(0.f, half / 4.f);
    std::vector<Body> bodies(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        Body& b = bodies[static_cast<size_t>(i)];
        const bool crowded = cluster && i % 4 != 0;
        b.x = crowded ? crowd(rng) : uniform(rng);
        b.y = crowded ? crowd(rng) : uniform(rng);
        b.r = radius(rng);
    }
    return bodies;
}

struct HashPass {
    double buildNs = 0;
    double queryNs = 0;
    uint64_t candidates = 0;
    uint64_t truePairs = 0;
};

// Build, then one query per body wide enough to reach any partner. Query time includes
// the exact circle test on the candidates, which is the work the candidate count drives.
HashPass RunHashPass(SpatialHash& hash, const std::vector<Body>& bodies, std::vector<flecs::entity_t>& out) {
    HashPass pass;
    const Clock::time_point buildStart = Clock::now();
    hash.clear();
    for (size_t i = 0; i < bodies.size(); ++i)
        hash.insert(static_cast<flecs::entity_t>(i + 1), bodies[i].x, bodies[i].y, bodies[i].r);
    pass.buildNs = NsSince(buildStart);

    const Clock::time_point queryStart = Clock::now();
    for (size_t i = 0; i < bodies.size(); ++i) {
        const Body& a = bodies[i];
        out.clear();
        hash.query(a.x, a.y, a.r + kMaxRadius, out);
        pass.candidates += out.size();
        for (flecs::entity_t id : out) {
            const size_t j = static_cast<size_t>(id - 1);
            if (j <= i)
                continue; // each unordered pair once
            const float dx = bodies[j].x - a.x, dy = bodies[j].y - a.y, rr = a.r + bodies[j].r;
            if (dx * dx + dy * dy < rr * rr)
                ++pass.truePairs;
        }
    }
    pass.queryNs = NsSince(queryStart);
    return pass;
}

// Mean time per pass over at least minNs of passes, after two warmup passes.
HashPass MeasureHash(SpatialHash& hash, const std::vector<Body>& bodies, double minNs) {
    std::vector<flecs::entity_t> out;
    out.reserve(bodies.size());
    RunHashPass(hash, bodies, out);
    HashPass last = RunHashPass(hash, bodies, out);
    HashPass sum;
    int passes = 0;
    while (passes < 1000 && (passes == 0 || sum.buildNs + sum.queryNs < minNs)) {
        last = RunHashPass(hash, bodies, out);
        sum.buildNs += last.buildNs;
        sum.queryNs += last.queryNs;
        ++passes;
    }
    last.buildNs = sum.buildNs / passes;
    last.queryNs = sum.queryNs / passes;
    return last;
}

void RunMicroHash(const Options& opt) {
    const std::vector<int> ns = opt.quick ? std::vector<int>{500, 1000} : std::vector<int>{500, 1000, 2000, 4000, 8000};
    const std::vector<float> cells =
        opt.quick ? std::vector<float>{128.f} : std::vector<float>{32.f, 64.f, 128.f, 256.f, 512.f};
    const double minNs = opt.quick ? 1e6 : 20e6;
    std::ofstream f(opt.out + "/micro_hash.csv");
    f << std::fixed << std::setprecision(1);
    f << "distribution,n,repeat,cell_size,mode,build_ns,query_ns,candidate_pairs,true_pairs,active_cells,"
         "max_cell_entities\n";
    SpatialHash hash;
    for (const bool cluster : {false, true}) {
        const char* dist = cluster ? "cluster" : "uniform";
        for (const int n : ns) {
            const std::vector<Body> bodies = MakeBodies(n, cluster, opt.seed);
            for (int repeat = 0; repeat < opt.repeats; ++repeat) {
                uint64_t expectedPairs = 0;
                for (const float cell : cells) {
                    hash.reset(cell);
                    hash.setBruteForce(false);
                    const HashPass p = MeasureHash(hash, bodies, minNs);
                    const SpatialHash::CellStats stats = hash.cellStats();
                    f << dist << ',' << n << ',' << repeat << ',' << cell << ",hash," << p.buildNs << ',' << p.queryNs
                      << ',' << p.candidates << ',' << p.truePairs << ',' << stats.activeCells << ','
                      << stats.maxEntities << '\n';
                    Require(cell == cells.front() || p.truePairs == expectedPairs, "pairs change with the cell size");
                    expectedPairs = p.truePairs;
                }
                // Brute force ignores the cell size, so it runs once per N.
                hash.reset(cells.front());
                hash.setBruteForce(true);
                const HashPass p = MeasureHash(hash, bodies, minNs);
                f << dist << ',' << n << ',' << repeat << ",0,brute," << p.buildNs << ',' << p.queryNs << ','
                  << p.candidates << ',' << p.truePairs << ",0,0\n";
                Require(p.truePairs == expectedPairs, "hash and brute force find different pairs");
                Require(p.candidates == static_cast<uint64_t>(n) * static_cast<uint64_t>(n),
                        "brute force must test every pair");
            }
            std::cout << "micro hash " << dist << " n=" << n << " done\n";
        }
    }
    hash.setBruteForce(false);
}

// ---- micro: pool ----
constexpr int kSteadyRounds = 10;

struct PoolRound {
    double acquireNs = 0;
    double releaseNs = 0;
};

// One burst: acquire and activate, as callers always add ActiveTag, then release them all.
PoolRound RunBurst(PoolManager& pool, int burst, std::vector<flecs::entity>& live) {
    PoolRound round;
    live.clear();
    const Clock::time_point acquireStart = Clock::now();
    for (int i = 0; i < burst; ++i) {
        flecs::entity e = pool.acquire(PoolType::Enemy);
        e.add<ActiveTag>();
        live.push_back(e);
    }
    round.acquireNs = NsSince(acquireStart);
    const Clock::time_point releaseStart = Clock::now();
    for (flecs::entity e : live)
        pool.release(e, PoolType::Enemy);
    round.releaseNs = NsSince(releaseStart);
    return round;
}

struct PoolResult {
    PoolRound first;
    PoolRound steady; // mean of the steady rounds
    AllocCount firstAllocs;
    double steadyNew = 0;
    double steadyFlecs = 0;
};

// A fresh world per call, so round 0 is the first burst the world has ever seen.
PoolResult RunPool(bool direct, int burst, bool counting) {
    flecs::world world;
    PoolManager pool;
    pool.init(world);
    pool.setDirectMode(direct);
    std::vector<flecs::entity> live;
    live.reserve(static_cast<size_t>(burst));
    PoolResult result;
    for (int round = 0; round <= kSteadyRounds; ++round) {
        const AllocCount before = ReadAllocs();
        gCountAllocs = counting;
        const PoolRound r = RunBurst(pool, burst, live);
        gCountAllocs = false;
        const AllocCount after = ReadAllocs();
        Require(pool.available(PoolType::Enemy) == pool.total(PoolType::Enemy), "pool did not get every entity back");
        if (round == 0) {
            result.first = r;
            result.firstAllocs = {after.newCount - before.newCount, after.flecsCount - before.flecsCount};
            continue;
        }
        result.steady.acquireNs += r.acquireNs / kSteadyRounds;
        result.steady.releaseNs += r.releaseNs / kSteadyRounds;
        result.steadyNew += static_cast<double>(after.newCount - before.newCount) / kSteadyRounds;
        result.steadyFlecs += static_cast<double>(after.flecsCount - before.flecsCount) / kSteadyRounds;
    }
    if (direct)
        Require(pool.directCreated() == pool.directDestroyed(), "direct mode leaked entities");
    return result;
}

void RunMicroPool(const Options& opt) {
    const std::vector<int> bursts = opt.quick ? std::vector<int>{100} : std::vector<int>{100, 500, 1000, 2000};
    std::ofstream f(opt.out + "/micro_pool.csv");
    f << std::fixed << std::setprecision(1);
    f << "mode,burst,repeat,phase,acquire_ns_per_op,release_ns_per_op,operator_new_count,flecs_alloc_count\n";
    for (const int burst : bursts) {
        for (const bool direct : {false, true}) {
            const char* mode = direct ? "direct" : "pool";
            // Counts come from their own pass and repeat on every timing row.
            const PoolResult counted = RunPool(direct, burst, true);
            if (direct)
                Require(counted.firstAllocs.flecsCount > 0, "the flecs allocation counter saw nothing");
            for (int repeat = 0; repeat < opt.repeats; ++repeat) {
                const PoolResult r = RunPool(direct, burst, false);
                f << mode << ',' << burst << ',' << repeat << ",first," << r.first.acquireNs / burst << ','
                  << r.first.releaseNs / burst << ',' << counted.firstAllocs.newCount << ','
                  << counted.firstAllocs.flecsCount << '\n';
                f << mode << ',' << burst << ',' << repeat << ",steady," << r.steady.acquireNs / burst << ','
                  << r.steady.releaseNs / burst << ',' << counted.steadyNew << ',' << counted.steadyFlecs << '\n';
            }
        }
        std::cout << "micro pool burst=" << burst << " done\n";
    }
}

// ---- macro: the real world with N chasing enemies ----
// Fire scenes: worst-case loadouts picked from the H1 probe (out/devtool/evidence/H1-fire-probe.txt).
// Start keeps the ship's starter weapon. Mix fills all 24 slots with ultimates (about 4000 live
// shots). Pierce fills them with the piercing ultimate against immortal enemies, so the crowd stays
// packed while ~340 shots cross it: the slowest case for the hash.
enum class Loadout { None, Start, Mix, Pierce };

struct MacroConfig {
    bool churn = false;
    bool brute = false;
    bool direct = false;
    int n = 0;
    Loadout fire = Loadout::None;
};

const char* SceneName(const MacroConfig& c) {
    switch (c.fire) {
    case Loadout::Start:
        return "fire_start";
    case Loadout::Mix:
        return "fire_mix";
    case Loadout::Pierce:
        return "fire_pierce";
    default:
        return c.churn ? "churn" : "crowd";
    }
}

// Fire scenes keep fewer frames and repeats: brute force there costs up to 0.7 s per frame.
int MeasureFrames(const Options& opt, const MacroConfig& c) {
    return c.fire == Loadout::None ? opt.measureFrames : std::min(opt.measureFrames, 120);
}

int Repeats(const Options& opt, const MacroConfig& c) {
    return c.fire == Loadout::None ? opt.repeats : std::min(opt.repeats, 3);
}

void GiveLoadout(flecs::entity player, Loadout loadout) {
    std::vector<std::string> keys;
    if (loadout == Loadout::Mix) {
        for (const char* key : {"short_gun_ultimate", "scatter_gun_ultimate", "piercing_gun_ultimate",
                                "bomb_gun_ultimate", "seed_gun_ultimate", "ricochet_gun_ultimate",
                                "blackhole_gun_ultimate", "scatter_gun_ultimate"})
            keys.insert(keys.end(), 3, key);
    } else if (loadout == Loadout::Pierce) {
        keys.assign(kMaxWeaponSlots, "piercing_gun_ultimate");
    }
    if (keys.empty())
        return;
    auto& weapons = player.get_mut<PlayerWeapons>();
    weapons = {};
    for (const std::string& key : keys) {
        int id = -1;
        for (const WeaponDef& def : gDataRegistry.getAllWeapons())
            if (def.key == key)
                id = def.id;
        Require(id >= 0, "loadout weapon missing from data/weapons.json");
        weapons.slots[weapons.count++] = {id, 0.f, 3, true};
    }
}

struct MacroRun {
    std::vector<double> frameMs;
    double candidatesPerFrame = 0;
    double shotsPerFrame = 0;
    AllocCount allocs;
    int nMin = 0;
    int nMax = 0;
};

// Player as spacevivor_balance builds it with ship 0 and the fresh profile.
flecs::entity MakePlayer(flecs::world& world) {
    const auto& pd = gDataRegistry.getPlayer();
    const auto& ship = GetPlayerShipDefinition(static_cast<PlayerShipId>(0));
    PlayerWeapons weapons{};
    GiveWeapon(weapons, ship.starterWeaponDefId);
    UpgradeHUDState hud{};
    hud.nextThresholdXP = calcUpgradeThresholdPower(1, pd.levelXpBase, pd.levelXpExponent);
    const float hp = ship.baseHp * gTechTreeBonuses.maxHPMult;
    const float magnet = pd.magnetRadius * gTechTreeBonuses.magnetRadiusMult;
    flecs::entity player =
        world.entity("Player")
            .add<PlayerTag>()
            .add<ActiveTag>()
            .set<TransformComponent>({0, 0})
            .set<VelocityComponent>({})
            .set<HPComponent>({hp, hp})
            .set<HitboxComponent>({ship.hitboxRadius})
            .set<PlayerStats>({ship.baseSpeed * gTechTreeBonuses.moveSpeedMult, magnet, pd.acceleration, pd.drag})
            .set<DashState>({ship.dashSpeed, ship.dashDuration, ship.dashCooldown, ship.iframeDuration, 0, 0, 0, 0,
                             -1, false, false})
            .set<MagnetState>({magnet, true})
            .set<RenderComponent>({pd.visualSize, ship.tintR, ship.tintG, ship.tintB, 255})
            .set<SpriteComponent>({static_cast<uint8_t>(SpriteType::Player)})
            .set<PlayerShipSelection>({ship.id})
            .set<PlayerAbilityState>({})
            .set<GameStats>({})
            .set<InputComponent>({})
            .set<PlayerWeapons>(weapons)
            .set<UpgradeHUDState>(hud)
            .set<PlayerUpgrades>({})
            .set<WeaponQueueState>({})
            .set<ResultScreenState>({})
            .set<MetaProgressionData>({});
    SetActiveShipPassive(ship.id);
    return player;
}

// A fresh world per run. The three dev-tool switches keep N fixed: no shots, no director
// spawns or hazards, no player death. Churn replaces the oldest 2% of N at the start of every
// frame, inside the timed region, because that is the work the pool exists to make cheap.
// Fire scenes shoot, so they refill the dead back to N at the start of every frame instead.
// Warmup always runs on the hash; brute force only takes over for the measured frames, since
// the world it warms up is the same and brute warmup alone would take minutes in fire scenes.
MacroRun RunMacro(const Options& opt, const MacroConfig& c, bool counting) {
    const uint64_t seed = opt.seed;
    ResetUpgradeBonuses();
    ResetCombatSystemState(seed ^ 0xE7037ED1A0B428DBULL);
    ResetBulletHitSystemState(seed ^ 0x8EBC6AF09C88C6E3ULL);
    ResetBulletFactoryState(seed ^ 0x5A17D3C0B91E44F7ULL);
    ResetBossAbilitySystemState(seed ^ 0x589965CC75374CC3ULL);
    ResetUpgradeRNG(seed ^ 0x1D8E4E27C47D124FULL);
    ResetVFXSystemState();
    gUpgradeHUDIsActive = false;
    gBossIncoming = {};
    buildTechTreeBonuses(PlayerTechTree{});
    const auto& cam = gDataRegistry.getCamera();
    gCameraState.baseWidth = cam.baseWidth;
    gCameraState.baseHeight = cam.baseHeight;
    gCameraState.followSpeed = cam.followSpeed;
    gCameraState.camera.zoom = cam.zoom;
    gCameraState.camera.target = {0, 0};
    gSpatialHash.reset(gDataRegistry.getPhysics().spatialHashCellSize);
    gSpatialHash.setBruteForce(false);

    flecs::world world;
    InitECSWorld(world);
    gPoolManager.setDirectMode(c.direct);
    gSpawnDirector.init(&world, gDataRegistry.getEnvironmentDNA(), &gDataRegistry, &gCameraState, &gBossIncoming,
                        seed);
    ResetHazardsForNewRun(world, seed ^ 0x7A4D9E31C2865B0FULL);
    const bool fire = c.fire != Loadout::None;
    gDevToolHoldFire = !fire;
    gDevToolStopDirector = true;
    gDevToolPlayerInvincible = true;
    flecs::entity player = MakePlayer(world);
    GiveLoadout(player, c.fire);
    const float startHp = player.get<HPComponent>().current;

    auto enemies = world.query_builder<>().with<EnemyTag>().with<ActiveTag>().build();
    auto shots = world.query_builder<>().with<BulletTag>().with<ActiveTag>().build();
    auto hazards = world.query_builder<>().with<HazardTag>().with<ActiveTag>().build();
    std::deque<flecs::entity> live;
    const auto spawn = [&] {
        flecs::entity e = gSpawnDirector.spawnEnemyForDebug("mimic");
        Require(e.is_valid(), "mimic spawn failed");
        if (c.fire == Loadout::Pierce)
            e.set<HPComponent>({1e9f, 1e9f});
        if (c.churn)
            live.push_back(e);
    };
    for (int i = 0; i < c.n; ++i)
        spawn();
    const int replaced = c.churn ? std::max(1, c.n / 50) : 0;
    const auto step = [&] {
        for (int i = 0; i < replaced; ++i) {
            gPoolManager.release(live.front(), PoolType::Enemy);
            live.pop_front();
            spawn();
        }
        if (fire) {
            for (int missing = c.n - enemies.count(); missing > 0; --missing)
                spawn();
            if (counting)
                Require(enemies.count() == c.n, "the refill did not bring the enemy count back to N");
        }
        world.progress(1.f / 60.f);
    };

    for (int i = 0; i < opt.warmupFrames; ++i)
        step();
    gSpatialHash.setBruteForce(c.brute); // applies at the next frame's rebuild

    const int measureFrames = MeasureFrames(opt, c);
    MacroRun run;
    run.frameMs.reserve(static_cast<size_t>(measureFrames));
    run.nMin = run.nMax = enemies.count();
    const uint64_t candidatesBefore = gSpatialHash.candidatesTotal();
    const AllocCount allocsBefore = ReadAllocs();
    double shotsTotal = 0;
    for (int i = 0; i < measureFrames; ++i) {
        if (!counting) {
            const Clock::time_point start = Clock::now();
            step();
            run.frameMs.push_back(NsSince(start) / 1e6);
            continue;
        }
        gCountAllocs = true;
        step();
        gCountAllocs = false;
        const int n = enemies.count();
        run.nMin = std::min(run.nMin, n);
        run.nMax = std::max(run.nMax, n);
        shotsTotal += shots.count();
        // The mix loadout opens player black holes, which are hazards too, so only the
        // shot-free scenes check the hazard count.
        if (!fire) {
            Require(shots.count() == 0, "a shot was fired with hold fire on");
            Require(hazards.count() == 0, "a hazard spawned with the director stopped");
        }
    }
    if (counting) {
        const AllocCount after = ReadAllocs();
        run.allocs = {after.newCount - allocsBefore.newCount, after.flecsCount - allocsBefore.flecsCount};
        run.candidatesPerFrame =
            static_cast<double>(gSpatialHash.candidatesTotal() - candidatesBefore) / measureFrames;
        run.shotsPerFrame = shotsTotal / measureFrames;
        if (fire) {
            // n_min and n_max are read after the step, so they miss that frame's kills; the
            // refill itself is checked before every counted step.
            Require(run.shotsPerFrame > 0, "a fire scene fired no shot");
        } else {
            Require(run.nMin == c.n && run.nMax == c.n, "the enemy count left N");
        }
        Require(player.get<HPComponent>().current == startHp, "the player lost HP while invincible");
    }
    gDevToolHoldFire = gDevToolStopDirector = gDevToolPlayerInvincible = false;
    gPoolManager.setDirectMode(false);
    gSpatialHash.setBruteForce(false);
    return run;
}

double Percentile(const std::vector<double>& sorted, double p) {
    const size_t rank = static_cast<size_t>(std::ceil(p * static_cast<double>(sorted.size())));
    return sorted[std::clamp<size_t>(rank, 1, sorted.size()) - 1];
}

void RunMacroSuite(const Options& opt) {
    gDataRegistry.loadAll("data/");
    Require(gDataRegistry.isLoaded(), "data/ did not load, run from the repository root");
    const std::vector<int> ns = opt.quick ? std::vector<int>{250} : std::vector<int>{250, 500, 1000, 1500, 2000};
    std::ofstream f(opt.out + "/macro.csv");
    f << std::fixed << std::setprecision(4);
    f << "scene,n,repeat,frames,broadphase,allocation,frame_ms_mean,frame_ms_p50,frame_ms_p95,frame_ms_p99,"
         "candidate_pairs_per_frame,operator_new_count,flecs_alloc_count,n_min,n_max,shots_per_frame\n";
    // Crowd compares the broad phase, churn compares allocation.
    std::vector<MacroConfig> configs;
    for (const int n : ns) {
        configs.push_back({false, false, false, n});
        configs.push_back({false, true, false, n});
        configs.push_back({true, false, false, n});
        configs.push_back({true, false, true, n});
    }
    // Fire scenes compare the broad phase while the player shoots.
    for (const int n : ns)
        for (const Loadout loadout : {Loadout::Start, Loadout::Mix, Loadout::Pierce})
            for (const bool brute : {false, true}) {
                // Brute force with the mix loadout took 0.7 s per frame at N=1000 and 3.7 s at
                // N=2000 in the probe, so it stops at 1000 to keep a full run under an hour.
                if (brute && loadout == Loadout::Mix && n > 1000)
                    continue;
                configs.push_back({false, brute, false, n, loadout});
            }
    // Configs that share a scene and N take turns repeat by repeat (hash, brute, hash, ...). A laptop
    // CPU drifts in clock speed as it heats up, and running all hash repeats before all brute ones
    // put that drift on whichever arm ran later.
    for (size_t first = 0; first < configs.size();) {
        size_t last = first + 1;
        while (last < configs.size() && configs[last].n == configs[first].n &&
               std::string(SceneName(configs[last])) == SceneName(configs[first]))
            ++last;
        // Counters come from their own pass and repeat on every timing row.
        std::vector<MacroRun> counted;
        for (size_t i = first; i < last; ++i)
            counted.push_back(RunMacro(opt, configs[i], true));
        for (int repeat = 0; repeat < opt.repeats; ++repeat)
            for (size_t i = first; i < last; ++i) {
                const MacroConfig& c = configs[i];
                if (repeat >= Repeats(opt, c))
                    continue;
                const MacroRun& k = counted[i - first];
                MacroRun r = RunMacro(opt, c, false);
                std::sort(r.frameMs.begin(), r.frameMs.end());
                double sum = 0;
                for (double ms : r.frameMs)
                    sum += ms;
                f << SceneName(c) << ',' << c.n << ',' << repeat << ',' << r.frameMs.size() << ','
                  << (c.brute ? "brute" : "hash") << ',' << (c.direct ? "direct" : "pool") << ','
                  << sum / static_cast<double>(r.frameMs.size()) << ',' << Percentile(r.frameMs, 0.50) << ','
                  << Percentile(r.frameMs, 0.95) << ',' << Percentile(r.frameMs, 0.99) << ','
                  << k.candidatesPerFrame << ',' << k.allocs.newCount << ',' << k.allocs.flecsCount << ','
                  << k.nMin << ',' << k.nMax << ',' << k.shotsPerFrame << '\n';
            }
        for (size_t i = first; i < last; ++i)
            std::cout << "macro " << SceneName(configs[i]) << " n=" << configs[i].n
                      << (configs[i].brute ? " brute" : " hash") << (configs[i].direct ? " direct" : " pool")
                      << " done\n";
        first = last;
    }
}

std::string Timestamp(const char* format) {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    char buffer[32];
    std::strftime(buffer, sizeof buffer, format, &local);
    return buffer;
}

Options ParseOptions(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--quick") {
            opt.quick = true;
        } else if (arg == "--suite" && hasValue) {
            const std::string suite = argv[++i];
            if (suite != "micro" && suite != "macro" && suite != "all")
                throw std::runtime_error("--suite takes micro, macro or all");
            opt.micro = suite != "macro";
            opt.macro = suite != "micro";
        } else if (arg == "--out" && hasValue) {
            opt.out = argv[++i];
        } else if (arg == "--seed" && hasValue) {
            opt.seed = std::stoull(argv[++i]);
        } else {
            throw std::runtime_error("usage: spacevivor_benchmark [--quick] [--suite micro|macro|all] [--out <dir>] "
                                     "[--seed 1]");
        }
    }
    if (opt.quick) {
        opt.repeats = 1;
        opt.warmupFrames = 30;
        opt.measureFrames = 60;
    }
    return opt;
}
} // namespace

int main(int argc, char** argv) {
    try {
        Options opt = ParseOptions(argc, argv);
        // Quick runs only check results, so they may run in any build; numbers need Release.
        if (!opt.quick && std::string(BuildType()) != "Release")
            throw std::runtime_error(std::string("timing runs need a plain Release build, this is ") + BuildType());
        if (opt.out.empty())
            opt.out = "out/benchmark/" + Timestamp("%Y-%m-%d_%H%M");
        std::filesystem::create_directories(opt.out);
        InstallFlecsCounter();
        WriteMeta(opt, Timestamp("%Y-%m-%dT%H:%M:%S"));
        if (opt.micro) {
            RunMicroHash(opt);
            RunMicroPool(opt);
        }
        if (opt.macro)
            RunMacroSuite(opt);
        std::cout << "results in " << opt.out << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
