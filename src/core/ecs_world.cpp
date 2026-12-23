#include "core/ecs_world.hpp"
#include "core/pool_manager.hpp"
#include "core/spatial_hash.hpp"
#include "data/data_registry.hpp"
#include "flecs/addons/cpp/flecs.hpp"

// Include all components
#include "components/transform.hpp"
#include "components/physics.hpp"
#include "components/combat.hpp"
#include "components/gameplay.hpp"
#include "components/rendering.hpp"
#include "components/tags.hpp"
#include "components/input.hpp"
#include "components/bullet_effects.hpp"
#include "components/upgrades.hpp"
#include "components/boss_abilities.hpp"
#include "components/audio.hpp"
#include "components/vfx.hpp"
#include "components/meta_progression.hpp"
#include "components/player_ship.hpp"
#include "components/ability_effects.hpp"
#include "components/hazards.hpp"

// Include all systems
#include "systems/movement_system.hpp"
#include "systems/player_movement_system.hpp"
#include "systems/enemy_ai_system.hpp"
#include "systems/render_system.hpp"
#include "systems/debug_system.hpp"
#include "systems/input_system.hpp"
#include "systems/camera_system.hpp"
#include "systems/spatial_hash_system.hpp"
#include "systems/collision_system.hpp"
#include "systems/combat_system.hpp"
#include "systems/pickup_system.hpp"
#include "systems/weapon_system.hpp"
#include "systems/gem_system.hpp"
#include "systems/collector_system.hpp"
#include "systems/bullet_effect_system.hpp"
#include "systems/upgrade_hud_system.hpp"
#include "systems/boss_ability_system.hpp"
#include "systems/player_ability_system.hpp"
#include "systems/ability_effects.hpp"
#include "systems/hazard_system.hpp"
#include "systems/special_enemy_system.hpp"
#include "systems/audio_system.hpp"
#include "systems/vfx_system.hpp"
#include "core/spawn_director.hpp"

// Define phase globals
flecs::entity PhaseInput;
flecs::entity PhaseMovement;
flecs::entity PhaseCollision;
flecs::entity PhaseCombat;
flecs::entity PhaseAudio;
flecs::entity PhaseCameraUpdate;
flecs::entity PhaseRender;
flecs::entity PhaseDebug;

// Pool releases reset component values at once, but removing ActiveTag is deferred
// to the next sync point. An immediate system forces that sync point, so the
// camera, render and debug phases never see a released entity parked at (0, 0).
static void RegisterPresentationSyncSystem(flecs::world& world) {
    world.system("PresentationSyncSystem").kind(PhaseAudio).immediate().run([](flecs::iter&) {});
}

void InitECSWorld(flecs::world& world) {
    // Register all components (so Flecs names them in debug introspection)
    world.component<TransformComponent>();
    world.component<VelocityComponent>();
    world.component<HitboxComponent>();
    world.component<SeparationForceComponent>();
    world.component<HPComponent>();
    world.component<BulletComponent>();
    world.component<PlayerStats>();
    world.component<DashState>();
    world.component<MagnetState>();
    world.component<AIState>();
    world.component<EnemyMutationState>();
    world.component<GemData>();
    world.component<GemDropWeights>();
    world.component<RenderComponent>();
    world.component<SpriteComponent>();
    world.component<GameStats>();
    world.component<WeaponInstance>();
    world.component<PlayerWeapons>();
    world.component<PlayerTag>();
    world.component<EnemyTag>();
    world.component<DevToolSpawnTag>();
    world.component<BulletTag>();
    world.component<GemTag>();
    world.component<BossTag>();
    world.component<ActiveTag>();
    world.component<DeadTag>();
    world.component<InputComponent>();
    world.component<HollowTag>();
    world.component<HealthPickupTag>();
    world.component<MagnetBoostTag>();
    world.component<MagnetizedTag>();
    world.component<HealthPickupData>();

    // Bullet effect data components attached to bullet entities.
    world.component<PierceData>();
    world.component<RicochetData>();
    world.component<AOEData>();
    world.component<BlackHoleBulletData>();
    world.component<DecoyData>();
    world.component<CriticalHitData>();

    // Entity type and status tags.
    world.component<DecoyEntityTag>();
    world.component<EnemyBulletTag>();

    // Weapon pickup entities dropped by bosses.
    world.component<WeaponEntityTag>();
    world.component<WeaponPickupData>();
    world.component<WeaponQueueState>();

    // Contextual upgrade HUD state.
    world.component<UpgradeHUDCard>();
    world.component<UpgradeHUDState>();

    // Player upgrade ownership.
    world.component<PlayerUpgrades>();

    // Boss ability system.
    world.component<BossAbilitySet>();
    world.component<BossDamageCapState>();
    world.component<SprayBulletData>();

    // Audio engine components.
    world.component<AudioEvent>();

    // VFX components.
    world.component<FlashComponent>();
    world.component<ExplosionFx>();
    world.component<ExplosionFxTag>();

    // Result screen components.
    world.component<ResultScreenState>();
    world.component<ResultSnapshot>();

    // Meta-progression.
    world.component<MetaProgressionData>();

    // Selected ship runtime state and hazard attribution/motion state.
    world.component<PlayerShipSelection>();
    world.component<PlayerAbilityState>();
    world.component<ActiveAbilityEffects>();
    world.component<ContactDamageScale>();
    world.component<HazardTag>();
    world.component<HazardKillOutcome>();
    world.component<HazardMotionState>();
    world.component<HazardPickupDrift>();
    world.component<HazardSlowEffect>();
    world.component<AsteroidHazard>();
    world.component<MineHazard>();
    world.component<BlackHoleHazard>();
    world.component<HazardSystemState>();

    // Define custom phases in dependency order.
    // All depend on OnUpdate as the base.
    PhaseInput = world.entity("PhaseInput").add(flecs::Phase).depends_on(flecs::OnUpdate);

    PhaseMovement = world.entity("PhaseMovement").add(flecs::Phase).depends_on(PhaseInput);

    PhaseCollision = world.entity("PhaseCollision").add(flecs::Phase).depends_on(PhaseMovement);

    PhaseCombat = world.entity("PhaseCombat").add(flecs::Phase).depends_on(PhaseCollision);

    // Audio events are processed after all combat logic.
    PhaseAudio = world.entity("PhaseAudio").add(flecs::Phase).depends_on(PhaseCombat);

    // Camera update runs after audio so all gameplay state is final.
    PhaseCameraUpdate = world.entity("PhaseCameraUpdate").add(flecs::Phase).depends_on(PhaseAudio);

    PhaseRender = world.entity("PhaseRender").add(flecs::Phase).depends_on(PhaseCameraUpdate);

    PhaseDebug = world.entity("PhaseDebug").add(flecs::Phase).depends_on(PhaseRender);

    // Register all systems (order within same phase = registration order).
    RegisterAbilityEffectTickSystem(world); // PhaseInput: ability effect timers
    RegisterInputSystem(world);
    RegisterHazardMotionRestoreSystem(world); // PhaseMovement: restore slowed velocities before controller inputs
    RegisterPlayerMovementSystem(world);
    RegisterEnemyAISystem(world);
    RegisterCollectorMovementSystem(world);
    RegisterGemMagnetSystem(world); // PhaseMovement, before MovementSystem
    RegisterSpecialEnemyMovementSystem(world);
    RegisterHazardMovementSystem(world); // PhaseMovement, after AI/magnet and before integration
    RegisterMovementSystem(world);       // integrates all velocities into positions
    RegisterSpawnDirectorSystem(world);  // PhaseCollision, before SpatialHash
    RegisterCollisionSystem(world);
    RegisterSpatialHashSystem(world);
    RegisterSpecialEnemyCombatSystem(world);
    RegisterCombatSystem(world);        // PhaseCombat: damage, death, gem drop
    RegisterPickupSystem(world);        // PhaseCombat: health pickup + magnet boost collection
    RegisterWeaponEntitySystem(world);  // PhaseCombat: weapon entity lifetime + pickup
    RegisterWeaponSystem(world);        // PhaseCombat: auto-fire + bullet hit detection
    RegisterBulletEffectSystem(world);  // PhaseCombat: per-frame effect sub-systems
    RegisterGemCollectionSystem(world); // PhaseCombat: collect gems on overlap
    RegisterGemLifetimeSystem(world);   // PhaseCombat: expire old gems
    RegisterCollectorCombatSystem(world);
    RegisterUpgradeThresholdSystem(world); // PhaseCombat: XP threshold -> HUD trigger
    RegisterContextualHUDSystem(world);    // PhaseCombat: HUD input + timeout
    RegisterBossAbilitySystem(world);      // PhaseCombat: boss abilities tick
    RegisterPlayerAbilitySystem(world);    // PhaseCombat: ship active abilities
    RegisterHazardCombatSystem(world);     // PhaseCombat: hazard damage after boss/player abilities
    RegisterVFXSystem(world);              // PhaseCombat + PhaseCameraUpdate
    RegisterAudioSystem(world);            // PhaseAudio: collect/cull/play audio events
    RegisterPresentationSyncSystem(world); // PhaseAudio (last): apply deferred spawns/releases before presentation
    RegisterCameraSystem(world);
    RegisterRenderSystem(world);
    RegisterDebugSystem(world);

    // Pre-allocate object pools so gameplay never allocates entities on demand.
    gPoolManager.init(world);

    // Store pointers to globals as Flecs resources/singletons for dependency injection
    world.set<SpatialHashRef>({&gSpatialHash});
    world.set<PoolManagerRef>({&gPoolManager});
    world.set<DataRegistryRef>({&gDataRegistry});
}
