#pragma once

#include "flecs.h"
#include "core/spawn_director_model.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/physics.hpp"
#include "data/data_types.hpp"
#include <cstdint>
#include <array>

enum class DirectorWait { None, EmptyPool, Saving, Cadence, Crowd, Pressure, Placement, Pool };
enum class DirectorPace { Build, Peak, Fade, Rest };
struct DirectorDiagnostics {
    std::string pendingId;
    std::string lastSelectedId, lastSpawnedId;
    float pendingCost = 0.f, pendingAge = 0.f, budget = 0.f, pressure = 0.f;
    float playerDps = 0.f; // estimate behind the adaptive enemy HP multiplier
    DirectorWait wait = DirectorWait::None;
    DirectorPace pace = DirectorPace::Build;
    uint64_t selected = 0, spawned = 0, canceled = 0, poolFailures = 0;
};

// Directions around the player that the pressure sample marks as blocked or open.
constexpr int kPressureSectors = 12;

class DataRegistry;
struct CameraState;
struct BossIncomingState;
struct GameStats;

class SpawnDirector {
public:
    void init(flecs::world* world, const EnvironmentDNAData& dna, const DataRegistry* dataRegistry,
              CameraState* cameraState, BossIncomingState* bossIncomingState, uint64_t seed = 0);

    void tick(float dt, float px, float py, float pvx, float pvy, int activeEnemyCount, int activeGemCount,
              int activeHealthCount, int activeMagnetCount, GameStats* stats = nullptr);

    int threatLevel() const;            // 1-based current level number
    const DirectorDiagnostics& diagnostics() const { return diagnostics_; }

#ifdef SPACEVIVOR_DEVTOOL
    // Spawn one data-driven regular enemy for the debug control panel and
    // return its pooled entity so the panel can track ownership safely.
    flecs::entity spawnEnemyForDebug(const std::string& enemyId);

    // Spawn a boss through the gameplay path without moving the boss schedule.
    void spawnBossForDebug(int threatLevel);

    // Spawn one pickup at the place the director would choose. The caller checks the pool first.
    void spawnHealthPickupForDebug();
    void spawnMagnetBoostForDebug();
#endif

    // Reset to the initial state for game restart.
    void reset();

private:
    friend struct SpawnDirectorProbeAccess; // CPU-only audit reads purchasing state without changing policy.
    // Select a spawn position inside the annular zone.
    void pickSpawnPoint(float& outX, float& outY);

    // Deferred spawn...
    flecs::entity doSpawn(const SpawnPoolEntryData& entry, float hpMult, float speedMult, float spawnX, float spawnY);

    // Compute boss stats and spawn it.
    void doSpawnBoss(int threatLevel);

    // Spawn a boss entity from precomputed stats.
    void spawnBossEntity(int threatLevel, float bossHP, float bossRadius, float bossSpeed);

    // True if any active boss entity exists.
    bool checkBossAlive() const;

    // Mutation field: while a boss that carries the skill is alive, regular
    // enemies the director spawns may mutate. The roll uses its own RNG stream.
    struct MutationFieldState {
        bool active = false;
        float chance = 0.f;
        int maxRanged = 0;
        int rangedMinThreat = 0;
        int activeRanged = 0;
    };
    void updateMutationField();
    // Mutates the spawn components in place; returns true when HollowTag is needed.
    bool applyFieldMutation(const EnemyData& data, AIState& ai, HPComponent& hp, HitboxComponent& hitbox,
                            EnemyMutationState& state, uint8_t& r, uint8_t& g, uint8_t& b);

    // Weighted random index into a pool.
    int pickWeightedEntry(const std::vector<SpawnPoolEntryData>& pool);

    // Teleport enemies that have drifted too far off-screen back near the player.
    void repositionFarEnemies();
    void samplePressure();
    bool pickSafeSpawnPoint(const SpawnPoolEntryData& entry, float speedMult, float& x, float& y);
    float bossDelay(int targetLevel, bool first) const;

    // Health pickup spawn tick with randomized cooldown and probability check.
    void tickHealthPickups(float dt, int activeHealthCount);

    // Magnet Boost spawn tick with gem-threshold and cooldown checks.
    void tickMagnetBoosts(float dt, int activeGemCount, int activeMagnetCount);

    // Spawn a Health Pickup near the player.
    void doSpawnHealthPickup();

    // Spawn a Magnet Boost near the player.
    void doSpawnMagnetBoost();

    flecs::world* world_ = nullptr;
    EnvironmentDNAData dna_;

    // Dependencies
    const DataRegistry* dataRegistry_ = nullptr;
    CameraState* cameraState_ = nullptr;
    BossIncomingState* bossIncomingState_ = nullptr;

    int levelIdx_ = 0;       // index into dna_.levels
    float levelTimer_ = 0.f; // seconds elapsed in current level
    float budget_ = 0.f;     // accumulated spawn budget carried across frames
    // Player state set by the Flecs system each frame.
    float px_ = 0.f, py_ = 0.f;
    float pvx_ = 0.f, pvy_ = 0.f;

    // Health pickup spawn state.
    float hpWaitTimer_ = 0.f;  // countdown to next spawn attempt
    float hpWaitTarget_ = 0.f; // randomized wait duration

    // Magnet Boost spawn state.
    bool mbThresholdMet_ = false; // true when gem count crossed the threshold
    float mbWaitTimer_ = 0.f;     // countdown before re-check after threshold crossed
    float mbWaitTarget_ = 0.f;    // randomized wait duration
    float mbCooldownTimer_ = 0.f; // post-spawn cooldown

    uint64_t rng_ = 987654321012345678ULL; // XorShift64 state
    uint64_t choiceRng_ = 1, placementRng_ = 2, mutationRng_ = 3;
    MutationFieldState field_;
    uint64_t configGeneration_ = 0;
    SpawnPoolEntryData pending_;
    DirectorDiagnostics diagnostics_;
    float spawnRemaining_ = 0.f, repoRemaining_ = 0.f, pressureRemaining_ = 0.f;
    float playerDps_ = 0.f, dpsRefresh_ = 0.f; // cached player DPS estimate, refreshed twice a second
    float paceTimer_ = 0.f, bossRemaining_ = 0.f, bossRecovery_ = 0.f, bossAge_ = 0.f;
    int nextBossLevel_ = 2;
    bool wasBossAlive_ = false;
    std::array<float, kPressureSectors> hazardSectors_{};
};

extern SpawnDirector gSpawnDirector;

// Register the Flecs system that drives the SpawnDirector each frame.
// Must be called from InitECSWorld().
void RegisterSpawnDirectorSystem(flecs::world& world);
