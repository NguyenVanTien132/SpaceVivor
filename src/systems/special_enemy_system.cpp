#include "systems/special_enemy_system.hpp"
#include "components/special_enemies.hpp"
#include "components/hazards.hpp"
#include "components/gameplay.hpp"
#include "components/combat.hpp"
#include "components/physics.hpp"
#include "components/transform.hpp"
#include "components/tags.hpp"
#include "core/ecs_world.hpp"
#include "core/math_constants.hpp"
#include "core/spatial_hash.hpp"
#include "core/spawn_director.hpp"
#include "core/spawn_director_model.hpp"
#include "core/xorshift64.hpp"
#include "data/data_registry.hpp"
#include "systems/enemy_ai_shared.hpp"
#include "systems/hazard_system.hpp"
#include "systems/ability_effects.hpp"
#include "systems/audio_system.hpp"
#include "systems/upgrade_bonuses.hpp"
#include "render/camera_state.hpp"
#include <algorithm>
#include <cmath>

namespace {
float diameter() {
    return gDataRegistry.getPlayer().visualSize * 2.f;
}
float baseSpeed() {
    return 300.f * gDataRegistry.worldSpeedScale();
}
float rampByThreat(float lo, float hi, const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return lo + (hi - lo) * ComputeLinearThreatT(level, unlockLevel, t.scaleEndLevel);
}
bool poisonImmune(flecs::entity e) {
    const auto* s = e.try_get<SpecialEnemyState>();
    return s && s->tuning.kind == EnemyMechanic::Poison;
}
bool sonicImmune(flecs::entity e) {
    const auto* s = e.try_get<SpecialEnemyState>();
    return s && s->tuning.kind == EnemyMechanic::Sonic;
}
// In view with `inset` (fraction of the half-size) kept clear of the screen edge.
bool inViewInset(float x, float y, float inset) {
    if (!gCameraState.initialized)
        return true;
    const float z = std::max(.01f, gCameraState.camera.zoom), keep = 1.f - inset;
    return std::abs(x - gCameraState.camera.target.x) < gCameraState.baseWidth * .5f / z * keep &&
           std::abs(y - gCameraState.camera.target.y) < gCameraState.baseHeight * .5f / z * keep;
}
bool inView(float x, float y) {
    if (!gCameraState.initialized)
        return true;
    const float z = std::max(.01f, gCameraState.camera.zoom);
    return std::abs(x - gCameraState.camera.target.x) < gCameraState.baseWidth * .5f / z &&
           std::abs(y - gCameraState.camera.target.y) < gCameraState.baseHeight * .5f / z;
}
float hitRadius(flecs::entity e) {
    const auto* h = e.try_get<HitboxComponent>();
    return h ? (e.has<PlayerTag>() ? EffectivePlayerHitboxRadius(h->radius) : h->radius) : 0.f;
}
float segmentDistance(float x, float y, const PoisonTrailSegment& s) {
    const float dx = s.x2 - s.x1, dy = s.y2 - s.y1;
    const float length = dx * dx + dy * dy;
    const float t = length > .001f ? std::clamp(((x - s.x1) * dx + (y - s.y1) * dy) / length, 0.f, 1.f) : 0.f;
    return std::hypot(x - s.x1 - t * dx, y - s.y1 - t * dy);
}
void rebuildGrid(SpecialEnemyWorld& state) {
    state.poisonGrid.clear();
    for (size_t i = 0; i < state.trails.size(); ++i) {
        const auto& s = state.trails[i];
        const float radius = std::hypot(s.x2 - s.x1, s.y2 - s.y1) * .5f + s.radius;
        state.poisonGrid.insert(i, (s.x1 + s.x2) * .5f, (s.y1 + s.y2) * .5f, radius);
    }
}
bool validRock(flecs::entity r) {
    if (!r.is_alive() || !r.has<ActiveTag>())
        return false;
    const auto* a = r.try_get<AsteroidHazard>();
    return a && a->integrity > 0 && a->lifetime > 0 && a->breakRemaining <= 0 && r.has<TransformComponent>() &&
           r.has<VelocityComponent>() && r.has<HitboxComponent>();
}
void releaseRock(flecs::entity e, SpecialEnemyState& s) {
    if (s.rock) {
        auto r = e.world().entity(s.rock);
        if (r.is_alive())
            if (auto* a = r.try_get_mut<AsteroidHazard>()) {
                if (a->carrierId == e.id()) {
                    a->carrierId = 0;
                    r.set<VelocityComponent>({});
                }
            }
    }
    s.rock = 0;
    s.carrying = false;
    s.winding = false;
}
void placeRock(flecs::entity e, SpecialEnemyState& s) {
    auto r = e.world().entity(s.rock);
    if (!validRock(r))
        return;
    const auto p = e.get<TransformComponent>();
    const float offset = hitRadius(e) + r.get<HitboxComponent>().radius + diameter() * .08f;
    r.set<TransformComponent>({p.x + std::cos(s.facing) * offset, p.y + std::sin(s.facing) * offset});
    r.set<VelocityComponent>(e.get<VelocityComponent>());
}
void steer(VelocityComponent& v, const AIState& source, const EnemyAISimTarget& target, float dt, float mult = 1.f) {
    AIState ai = source;
    ai.speed *= mult;
    EnemyAIDirectSeekStep(v, ai, target, dt);
}
void carrierStep(flecs::entity e, SpecialEnemyState& s, const TransformComponent& p, VelocityComponent& v,
                 const AIState& ai, float px, float py, float dt) {
    const auto& t = s.tuning;
    auto world = e.world();
    const float d = diameter();
    auto& random = world.ensure<HazardSystemState>().randomState;
    const int threat = gSpawnDirector.threatLevel();
    const int unlock = gDataRegistry.getEnemy("carrier").unlockLevel;
    const float throwRange = CarrierThrowRange(t, threat, unlock);
    const float throwSpeed = CarrierThrowSpeed(t, threat, unlock);
    const float windup = CarrierWindup(t, threat, unlock);
    const float throwCooldown = CarrierThrowCooldown(t, threat, unlock);
    if (!s.initialized) {
        s.initialized = true;
        s.facing = std::atan2(py - p.y, px - p.x);
        auto r = SpawnAsteroid(world, p.x, p.y, 0, 0);
        if (r.is_valid()) {
            const auto& data = gDataRegistry.getEnemy("carrier");
            const float chance = CarrierLargeRockChance(t, threat, data.unlockLevel);
            const bool large = randF(random) < chance;
            const float lo = large ? std::max(t.smallRockDiameter, t.largeRockDiameter * .70f) : t.smallRockDiameter;
            const float hi = large ? t.largeRockDiameter : std::min(t.largeRockDiameter, t.smallRockDiameter * 1.33f);
            const float radius = d * (lo + (hi - lo) * randF(random)) * .5f;
            r.set<HitboxComponent>({radius});
            AsteroidHazard rockData{};
            rockData.carrierId = e.id();
            rockData.integrity = large ? 280.f : 180.f;
            r.set<AsteroidHazard>(rockData);
            const float offset = hitRadius(e) + radius + d * .08f;
            r.set<TransformComponent>({p.x + std::cos(s.facing) * offset, p.y + std::sin(s.facing) * offset});
            s.rock = r.id();
            s.carrying = true;
        }
        // Spawn's structural writes commit at the end of this system.
        v = {};
        return;
    }
    s.cooldown = std::max(0.f, s.cooldown - dt);
    if (s.rock && !validRock(world.entity(s.rock)))
        releaseRock(e, s);
    const float desired = std::atan2(py - p.y, px - p.x);
    const float diff = std::remainder(desired - s.facing, kTwoPi);
    s.facing += std::clamp(diff, -2.094395f * dt, 2.094395f * dt);
    if (s.carrying) {
        if (s.winding) {
            v = {};
            s.aimX = std::cos(s.facing);
            s.aimY = std::sin(s.facing);
            s.timer -= dt;
            if (s.timer <= 0) {
                auto r = world.entity(s.rock);
                auto& a = r.get_mut<AsteroidHazard>();
                a.carrierId = 0;
                a.launchOwner = e.id();
                r.set<VelocityComponent>({s.aimX * throwSpeed * baseSpeed(), s.aimY * throwSpeed * baseSpeed()});
                s.rock = 0;
                s.carrying = false;
                s.winding = false;
                s.timer = t.recovery;
                s.cooldown = throwCooldown;
                EmitAudioEvent(SoundID::kEnemyFire, .85f, p.x, p.y, 65);
            }
        } else {
            steer(v, ai, {p.x, p.y, px, py, 0, 0}, dt, t.carriedSpeedMultiplier);
            if (s.cooldown <= 0 && std::hypot(px - p.x, py - p.y) <= throwRange * d && inView(p.x, p.y)) {
                s.winding = true;
                s.timer = windup;
                s.aimX = std::cos(s.facing);
                s.aimY = std::sin(s.facing);
                v = {};
                EmitAudioEvent(SoundID::kEnemyWarning, .7f, p.x, p.y, 25);
            }
        }
        if (s.carrying)
            placeRock(e, s);
        return;
    }
    if (s.timer > 0) {
        s.timer = std::max(0.f, s.timer - dt);
        v = {};
        return;
    }
    // The rock is only the one it spawned with: it never picks up rocks lying on the map.
    steer(v, ai, {p.x, p.y, px, py, 0, 0}, dt);
}
// Bomber: chase, lay one mine, wind up (stationary telegraph with a locked
// heading), then lunge along that heading. Contact and expiry are resolved by
// the combat system, which owns the detonation.
void bomberStep(flecs::entity e, SpecialEnemyState& s, const TransformComponent& p, VelocityComponent& v, float px,
                float py, float pr, float dt) {
    const auto& t = s.tuning;
    const int threat = gSpawnDirector.threatLevel();
    const int unlock = gDataRegistry.getEnemy("bomber").unlockLevel;
    const float lungeSpeed = BomberLungeSpeed(t, threat, unlock);
    const float lungeRange = BomberLungeRange(t, threat, unlock);
    const float windup = BomberWindup(t, threat, unlock);

    if (s.lunging) {
        v.vx = s.lungeX * lungeSpeed * baseSpeed();
        v.vy = s.lungeY * lungeSpeed * baseSpeed();
        return;
    }
    if (s.armed) {
        v = {};
        e.set<TransformComponent>({s.anchorX, s.anchorY});
        s.timer -= dt;
        if (s.timer <= 0.f) {
            s.armed = false;
            s.lunging = true;
            s.timer = t.lungeDuration;
        }
        return;
    }
    const float d = diameter(), dist = std::hypot(px - p.x, py - p.y);
    if (!inView(p.x, p.y))
        return;
    if (!s.minesLaid && dist <= t.mineRange * d) {
        s.searchTimer = std::max(0.f, s.searchTimer - dt);
        // A full mine cap only delays the mine; the bomber keeps coming either way.
        if (s.searchTimer <= 0.f) {
            flecs::world world = e.world();
            if (SpawnEnemyMine(world, e, p.x, p.y).is_valid())
                s.minesLaid = true;
            else
                s.searchTimer = 1.f;
        }
    }
    if (dist <= hitRadius(e) + pr + lungeRange * d) {
        s.armed = true;
        s.timer = windup;
        s.anchorX = p.x;
        s.anchorY = p.y;
        const float len = std::max(.001f, dist);
        s.lungeX = (px - p.x) / len;
        s.lungeY = (py - p.y) / len;
        EmitAudioEvent(SoundID::kEnemyWarning, .9f, p.x, p.y, 20);
    }
}
} // namespace

float CarrierThrowRange(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.throwRange, t.throwRange * 1.6f, t, level, unlockLevel);
}
float CarrierThrowSpeed(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.throwSpeed, t.throwSpeed * 1.5f, t, level, unlockLevel);
}
float CarrierWindup(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.windup, t.windup * 0.55f, t, level, unlockLevel);
}
float CarrierThrowCooldown(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.throwCooldown, t.throwCooldown * 0.6f, t, level, unlockLevel);
}

float BomberBlastRadius(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.blastRadius, t.blastRadius * 1.6f, t, level, unlockLevel);
}
float BomberLungeRange(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.lungeRange, t.lungeRange * 1.6f, t, level, unlockLevel);
}
float BomberLungeSpeed(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.lungeSpeed, t.lungeSpeed * 1.5f, t, level, unlockLevel);
}
float BomberWindup(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.windup, t.windup * 0.6f, t, level, unlockLevel);
}

float PoisonTrailLifetime(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.trailLifetime, t.trailLifetime * 2.0f, t, level, unlockLevel);
}
float PoisonTrailWidth(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.trailWidth, t.trailWidth * 1.4f, t, level, unlockLevel);
}
float PoisonCooldownSlowSeconds(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.poisonCdSlowSeconds, t.poisonCdSlowSeconds * 2.0f, t, level, unlockLevel);
}

float SonicWaveSpeed(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.sonicSpeed, t.sonicSpeed * 1.4f, t, level, unlockLevel);
}
float SonicWaveHalfAngle(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.sonicHalfAngle, t.sonicHalfAngle * 1.5f, t, level, unlockLevel);
}
float SonicWaveSlowSeconds(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.sonicSlowSeconds, t.sonicSlowSeconds * 1.6f, t, level, unlockLevel);
}

float PoisonCooldownSlow(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.poisonCdSlowMin, t.poisonCdSlowMax, t, level, unlockLevel);
}
float SonicWaveSlow(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.sonicSlowMin, t.sonicSlowMax, t, level, unlockLevel);
}
float SonicWaveLifetime(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return rampByThreat(t.sonicLifetimeMin, t.sonicLifetimeMax, t, level, unlockLevel);
}
int SonicActiveCap(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return static_cast<int>(std::lround(rampByThreat(static_cast<float>(t.sonicMaxActive),
                                                     static_cast<float>(t.sonicMaxActiveLate), t, level, unlockLevel)));
}
int CountActiveSonicShooters(flecs::world& world) {
    int count = 0;
    world.query_builder<const SpecialEnemyState>().with<EnemyTag>().with<ActiveTag>().build().each(
        [&](flecs::entity, const SpecialEnemyState& s) {
            if (s.tuning.kind == EnemyMechanic::Sonic)
                ++count;
        });
    return count;
}

namespace {
// Sonic: the ordinary seek brings it into view, where it parks and fires each wave
// after its cooldown. With every wave spent it simply chases like any other enemy.
void sonicStep(flecs::entity e, SpecialEnemyState& s, const TransformComponent& p, VelocityComponent& v,
               SpecialEnemyWorld& state, float px, float py, float dt) {
    const auto& t = s.tuning;
    if (s.shotsFired >= t.sonicShots)
        return;
    if (!s.stopped) {
        if (!inViewInset(p.x, p.y, t.sonicEdgeInset))
            return;
        s.stopped = true;
        s.timer = t.sonicCooldowns[0];
    }
    v = {};
    s.timer -= dt;
    if (s.timer > 0.f)
        return;
    // A full board only delays the shot; the cap keeps the screen readable.
    if (static_cast<int>(state.waves.size()) >= t.sonicWaveCap) {
        s.timer = .25f;
        return;
    }
    const float len = std::max(.001f, std::hypot(px - p.x, py - p.y));
    const int level = gSpawnDirector.threatLevel(), unlock = gDataRegistry.getEnemy("sonic").unlockLevel;
    SonicWave wave{};
    wave.x = p.x;
    wave.y = p.y;
    wave.dirX = (px - p.x) / len;
    wave.dirY = (py - p.y) / len;
    wave.halfAngle = SonicWaveHalfAngle(t, level, unlock) * 0.0174532925f;
    wave.speed = SonicWaveSpeed(t, level, unlock) * baseSpeed();
    wave.lifetime = SonicWaveLifetime(t, level, unlock);
    wave.slow = SonicWaveSlow(t, level, unlock);
    wave.slowSeconds = SonicWaveSlowSeconds(t, level, unlock);
    wave.falloff = t.sonicFalloff;
    wave.source = e.id();
    state.waves.push_back(wave);
    ++s.shotsFired;
    if (s.shotsFired < t.sonicShots)
        s.timer = t.sonicCooldowns[s.shotsFired];
    EmitAudioEvent(SoundID::kEnemyFire, .9f, p.x, p.y, 60);
}
} // namespace

float CarrierLargeRockChance(const EnemyMechanicTuning& t, int level, int unlockLevel) {
    return std::clamp(t.largeChance + std::max(0, level - unlockLevel) * t.largeChancePerLevel, 0.f, t.largeChanceMax);
}

void RegisterSpecialEnemyMovementSystem(flecs::world& world) {
    world.ensure<SpecialEnemyWorld>();
    auto enemies = world.query_builder<const TransformComponent, VelocityComponent, const AIState, SpecialEnemyState>()
                       .with<EnemyTag>()
                       .with<ActiveTag>()
                       .build();
    auto players = world.query_builder<const TransformComponent, const HitboxComponent>()
                       .with<PlayerTag>()
                       .with<ActiveTag>()
                       .build();
    world.system("SpecialEnemyMovement").kind(PhaseMovement).run([&world, enemies, players](flecs::iter& it) {
        const float dt = it.delta_time();
        if (dt <= 0 || IsTimeFrozen(it.world()))
            return;
        auto& state = world.ensure<SpecialEnemyWorld>();
        for (auto& s : state.trails)
            s.age += dt;
        // Retain the just-expired interval until combat has accounted for it.
        float px = 0, py = 0, pr = 0;
        bool found = false;
        players.each([&](flecs::entity e, const TransformComponent& p, const HitboxComponent&) {
            px = p.x;
            py = p.y;
            pr = hitRadius(e);
            found = true;
        });
        enemies.each([&](flecs::entity e, const TransformComponent& p, VelocityComponent& v, const AIState& ai,
                         SpecialEnemyState& s) {
            if (const auto* hp = e.try_get<HPComponent>(); hp && hp->current <= 0) {
                v = {};
                return;
            }
            if (IsSuppressedFor(e))
                return; // the AI steers it like any other chaser
            if (s.tuning.kind == EnemyMechanic::Carrier) {
                if (found)
                    carrierStep(e, s, p, v, ai, px, py, dt);
                return;
            }
            if (s.tuning.kind == EnemyMechanic::Poison && !s.initialized) {
                s.initialized = true;
                s.lastX = p.x;
                s.lastY = p.y;
            }
            if (s.tuning.kind == EnemyMechanic::Bomber && found)
                bomberStep(e, s, p, v, px, py, pr, dt);
            if (s.tuning.kind == EnemyMechanic::Sonic && found)
                sonicStep(e, s, p, v, state, px, py, dt);
        });
    });
}

void SuppressSpecialEnemy(flecs::entity e) {
    auto* s = e.try_get_mut<SpecialEnemyState>();
    if (!s)
        return;
    if (s->tuning.kind == EnemyMechanic::Carrier)
        releaseRock(e, *s);
    s->armed = s->lunging = s->winding = s->stopped = false;
    s->timer = 0;
}

void HandleSpecialEnemyDeath(flecs::entity e) {
    auto* s = e.try_get_mut<SpecialEnemyState>();
    if (!s)
        return;
    if (s->tuning.kind == EnemyMechanic::Carrier)
        releaseRock(e, *s);
    if (s->tuning.kind == EnemyMechanic::Bomber) {
        const auto p = e.get<TransformComponent>();
        auto& state = e.world().ensure<SpecialEnemyWorld>();
        const auto& t = s->tuning;
        const int threat = gSpawnDirector.threatLevel();
        const int unlock = gDataRegistry.getEnemy("bomber").unlockLevel;
        const float blastRadius = BomberBlastRadius(t, threat, unlock);
        // Its own lunge ends in the full blast; a bomber shot down first only
        // leaves a short, smaller one, never a long fuse.
        const bool own = s->detonate;
        const float fuse = own ? t.fuse : t.deathFuse;
        state.bombs.push_back({s->armed ? s->anchorX : p.x, s->armed ? s->anchorY : p.y, fuse, fuse,
                               blastRadius * diameter() * (own ? 1.f : t.deathRadiusMult),
                               t.blastDamage * (own ? 1.f : t.deathDamageMult)});
        if (!own)
            EmitAudioEvent(SoundID::kEnemyWarning, .9f, p.x, p.y, 20);
    }
}

void RegisterSpecialEnemyCombatSystem(flecs::world& world) {
    world.ensure<SpecialEnemyWorld>();
    auto enemies =
        world.query_builder<const TransformComponent, SpecialEnemyState>().with<ActiveTag>().with<EnemyTag>().build();
    auto targets =
        world.query_builder<const TransformComponent, const HitboxComponent, HPComponent>().with<ActiveTag>().build();
    auto players = world.query_builder<const TransformComponent, const HitboxComponent>()
                       .with<PlayerTag>()
                       .with<ActiveTag>()
                       .build();
    world.system("SpecialEnemyCombat").kind(PhaseCombat).run([&world, enemies, targets, players](flecs::iter& it) {
        const float dt = it.delta_time();
        if (dt <= 0)
            return;
        if (IsTimeFrozen(world)) { // trails, bombs and waves wait; only ship debuffs tick
            targets.each([&](flecs::entity e, const TransformComponent&, const HitboxComponent&, HPComponent&) {
                if (e.has<PlayerTag>())
                    TickCooldownSlow(e, dt);
            });
            return;
        }
        auto& state = world.ensure<SpecialEnemyWorld>();
        const float d = diameter();
        enemies.each([&](flecs::entity e, const TransformComponent& p, SpecialEnemyState& s) {
            if (const auto* hp = e.try_get<HPComponent>(); hp && hp->current <= 0)
                return;
            if (s.tuning.kind == EnemyMechanic::Carrier && s.carrying)
                placeRock(e, s);
            const bool suppressed = IsSuppressedFor(e);
            // Keep the sample point on the enemy so resuming never lays a trail across the gap.
            if (suppressed && s.tuning.kind == EnemyMechanic::Poison) {
                s.lastX = p.x;
                s.lastY = p.y;
            }
            if (s.tuning.kind == EnemyMechanic::Poison && s.initialized && !suppressed) {
                const float dx = p.x - s.lastX, dy = p.y - s.lastY;
                // Resample real movement at fixed spatial spacing, independent of frame rate.
                const float distance = std::hypot(dx, dy), spacing = d * .15f;
                if (distance > d * 12) {
                    s.lastX = p.x;
                    s.lastY = p.y;
                    return;
                } // reposition is not a trail across the map
                if (distance >= spacing) {
                    const int count = static_cast<int>(distance / spacing);
                    const int threat = gSpawnDirector.threatLevel();
                    const int unlock = gDataRegistry.getEnemy("toxic").unlockLevel;
                    const float cdSlow = PoisonCooldownSlow(s.tuning, threat, unlock);
                    const float trailLifetime = PoisonTrailLifetime(s.tuning, threat, unlock);
                    const float trailWidth = PoisonTrailWidth(s.tuning, threat, unlock);
                    const float cdSlowSeconds = PoisonCooldownSlowSeconds(s.tuning, threat, unlock);
                    float x = s.lastX, y = s.lastY;
                    for (int i = 1; i <= count; ++i) {
                        const float nx = s.lastX + dx * (i * spacing / distance),
                                    ny = s.lastY + dy * (i * spacing / distance);
                        state.trails.push_back({x, y, nx, ny, trailWidth * d * .5f, 0, trailLifetime,
                                                s.tuning.trailWarning, s.tuning.poisonDps, cdSlow, e.id(),
                                                cdSlowSeconds});
                        x = nx;
                        y = ny;
                    }
                    s.lastX = x;
                    s.lastY = y;
                }
            }
            if (s.tuning.kind == EnemyMechanic::Bomber && s.lunging) {
                s.timer -= dt;
                bool touching = false;
                players.each([&](flecs::entity player, const TransformComponent& pp, const HitboxComponent&) {
                    if (std::hypot(pp.x - p.x, pp.y - p.y) <= hitRadius(e) + hitRadius(player))
                        touching = true;
                });
                if (touching || s.timer <= 0.f) {
                    s.timer = 0;
                    s.detonate = true;
                    // Combat's death path owns the single transfer to a detached bomb/reward.
                    e.get_mut<HPComponent>().current = 0;
                    e.set<HazardKillOutcome>({false, true, false});
                }
            }
        });
        const bool hasTrails = !state.trails.empty();
        if (hasTrails)
            rebuildGrid(state);

        static thread_local std::vector<flecs::entity_t> nearby;

        // Sonic waves: each front sweeps every mobile target it newly covers, once.
        // Bosses, other shooters, mines and pickups are never touched.
        auto sweepWaveTarget = [](SonicWave& w, float front, float range, flecs::entity e, const TransformComponent& p,
                                  const HPComponent& hp) {
            if (hp.current <= 0 || (!e.has<PlayerTag>() && !e.has<EnemyTag>()) || e.has<BossTag>() ||
                !e.has<VelocityComponent>() || sonicImmune(e))
                return;
            const uint64_t id = e.id();
            if (std::find(w.swept.begin(), w.swept.end(), id) != w.swept.end())
                return;
            const float dx = p.x - w.x, dy = p.y - w.y, r = hitRadius(e);
            const float maxDist = front + r;
            const float distSq = dx * dx + dy * dy;
            if (distSq > maxDist * maxDist)
                return;
            const float dist = std::sqrt(distSq);
            if (dist > r) {
                const float cosine = std::clamp((dx * w.dirX + dy * w.dirY) / dist, -1.f, 1.f);
                if (std::acos(cosine) - std::asin(std::min(1.f, r / dist)) > w.halfAngle)
                    return;
            }
            w.swept.push_back(id);
            const float reach = std::clamp(dist / std::max(1.f, range), 0.f, 1.f);
            const float strength = w.slow * (1.f - (1.f - w.falloff) * reach);
            ApplyHazardSlow(e, w.slowSeconds, 1.f - strength);
        };
        for (auto& w : state.waves) {
            w.age += dt;
            const float front = std::min(w.range(), w.speed * w.age), range = w.range();
            if (w.age > w.lifetime)
                continue;
            players.each([&](flecs::entity player, const TransformComponent& p, const HitboxComponent&) {
                if (const auto* hp = player.try_get<HPComponent>())
                    sweepWaveTarget(w, front, range, player, p, *hp);
            });
            nearby.clear();
            gSpatialHash.query(w.x, w.y, front, nearby);
            for (flecs::entity_t eid : nearby) {
                flecs::entity e = world.entity(eid);
                if (!e.is_alive() || !e.has<ActiveTag>())
                    continue;
                const auto* p = e.try_get<TransformComponent>();
                const auto* hp = e.try_get<HPComponent>();
                if (p && hp)
                    sweepWaveTarget(w, front, range, e, *p, *hp);
            }
        }

        if (hasTrails) {
            targets.each([&](flecs::entity e, const TransformComponent& p, const HitboxComponent&, HPComponent& hp) {
                if (e.has<PlayerTag>())
                    TickCooldownSlow(e, dt);
                if ((!e.has<PlayerTag>() && !e.has<EnemyTag>()) || hp.current <= 0)
                    return;
                float damage = 0, cdSlow = 0, cdSeconds = 0;
                const float radius = hitRadius(e);
                const auto* dash = e.try_get<DashState>();
                const bool immune = poisonImmune(e) || (e.has<PlayerTag>() && dash && dash->iframeActive);
                if (!immune) {
                    nearby.clear();
                    state.poisonGrid.query(p.x, p.y, radius, nearby);
                    for (auto index : nearby) {
                        const auto& s = state.trails[index];
                        const float duration =
                            std::max(0.f, std::min(s.age, s.lifetime) - std::max(s.age - dt, s.warning));
                        if (duration > 0 && segmentDistance(p.x, p.y, s) <= s.radius + radius) {
                            damage = std::max(damage, s.dps * duration);
                            if (s.cooldownSlow > cdSlow) {
                                cdSlow = s.cooldownSlow;
                                cdSeconds = s.cooldownSlowSeconds;
                            }
                        }
                    }
                }
                // Enemies carry no cooldowns; only the ship is slowed.
                if (cdSlow > 0 && e.has<PlayerTag>())
                    ApplyCooldownSlow(e, cdSeconds, cdSlow);
                auto* exposure = e.try_get_mut<PoisonExposure>();
                if (damage > 0 || exposure) {
                    if (!exposure)
                        exposure = &e.ensure<PoisonExposure>();
                    exposure->pending += damage;
                    exposure->elapsed += dt;
                    if (immune) {
                        exposure->pending = 0;
                        exposure->elapsed = 0;
                    } else if (exposure->elapsed + 1e-6f >= .25f || damage <= 0) {
                        const float amount = exposure->pending;
                        exposure->pending = 0;
                        exposure->elapsed = damage <= 0 ? 0 : std::fmod(exposure->elapsed + 1e-6f, .25f);
                        ApplyEnemyHazardDamage(world, e, amount);
                    }
                }
            });
        } else {
            players.each([&](flecs::entity player, const TransformComponent&, const HitboxComponent&) {
                TickCooldownSlow(player, dt);
            });
            // Flush any residual pending poison exposure after the last trail expires.
            targets.each([&](flecs::entity e, const TransformComponent&, const HitboxComponent&, HPComponent& hp) {
                auto* exposure = e.try_get_mut<PoisonExposure>();
                if (!exposure)
                    return;
                if (hp.current <= 0 || (!e.has<PlayerTag>() && !e.has<EnemyTag>()))
                    return;
                const auto* dash = e.try_get<DashState>();
                const bool immune = poisonImmune(e) || (e.has<PlayerTag>() && dash && dash->iframeActive);
                if (immune) {
                    exposure->pending = 0;
                    exposure->elapsed = 0;
                } else {
                    const float amount = exposure->pending;
                    exposure->pending = 0;
                    exposure->elapsed = 0;
                    if (amount > 0.f)
                        ApplyEnemyHazardDamage(world, e, amount);
                }
            });
        }
        // Only bombs already present at the beginning of this loop can detonate.
        // Chain deaths transfer into new bombs through CombatSystem afterwards.
        for (auto& b : state.bombs) {
            if (b.exploded) {
                b.effectRemaining -= dt;
                continue;
            }
            b.remaining -= dt;
            if (b.remaining > 0)
                continue;
            b.exploded = true;
            b.effectRemaining = kMineBlastSeconds;
            players.each([&](flecs::entity player, const TransformComponent& p, const HitboxComponent&) {
                const auto* hp = player.try_get<HPComponent>();
                const float reach = b.radius + hitRadius(player);
                const float dx = p.x - b.x, dy = p.y - b.y;
                if (hp && hp->current > 0 && dx * dx + dy * dy <= reach * reach)
                    ApplyEnemyHazardDamage(world, player, b.damage);
            });
            nearby.clear();
            gSpatialHash.query(b.x, b.y, b.radius, nearby);
            for (flecs::entity_t eid : nearby) {
                flecs::entity e = world.entity(eid);
                if (!e.is_alive() || !e.has<ActiveTag>() || !e.has<EnemyTag>())
                    continue;
                const auto* p = e.try_get<TransformComponent>();
                const auto* hp = e.try_get<HPComponent>();
                if (!p || !hp || hp->current <= 0)
                    continue;
                const float reach = b.radius + hitRadius(e);
                const float dx = p->x - b.x, dy = p->y - b.y;
                if (dx * dx + dy * dy <= reach * reach)
                    ApplyEnemyHazardDamage(world, e, b.damage);
            }
            EmitAudioEvent(SoundID::kEnemyDeath, 1.f, b.x, b.y, 25);
        }
        state.bombs.erase(std::remove_if(state.bombs.begin(), state.bombs.end(),
                                         [](const SuicideBomb& b) { return b.exploded && b.effectRemaining <= 0; }),
                          state.bombs.end());
        state.waves.erase(std::remove_if(state.waves.begin(), state.waves.end(),
                                         [](const SonicWave& w) { return w.age >= w.lifetime + .3f; }),
                          state.waves.end());
        state.trails.erase(std::remove_if(state.trails.begin(), state.trails.end(),
                                          [](const PoisonTrailSegment& s) { return s.age >= s.lifetime; }),
                           state.trails.end());
    });
}
