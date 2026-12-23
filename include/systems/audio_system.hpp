#pragma once

#include "flecs.h"
#include "components/audio.hpp"

// Audio engine: event-driven ECS integration.

// Debug stats exposed for the ImGui debug panel in debug_system.cpp.
struct AudioDebugStats {
    int poolIdle = 0;
    int processed = 0;
    int culled = 0;
    int droppedEvents = 0; // cumulative pool-exhaustion drops
    bool isDucking = false;
    float duckTimer = 0.f;
    int activeVoices = 0;
    int peakVoices = 0;
};
extern AudioDebugStats gAudioDebugStats;

// Register audio processing system into the ECS world.
// Call from InitECSWorld() after phases are declared.
void RegisterAudioSystem(flecs::world& world);
void ResetAudioSystemState(flecs::world& world);

// Call once after InitAudioDevice(): loads data/audio.json and fills the
// Variant buffers, alias voices and mix policies. Skips missing files gracefully.
void LoadAudioResources(flecs::world& world);

// UnloadSound() all loaded sounds and clear the resource map. Call before
// CloseAudioDevice() at shutdown to release the audio buffers.
void UnloadAudioResources();

// Emit a one-shot sound event from any gameplay system into the frame audio queue.
// Drops the event if the priority-gated queue capacity is reached.
void EmitAudioEvent(SoundId soundId, float volume = 1.f, float posX = 0.f, float posY = 0.f, uint8_t priority = 128);

// Runtime volume control (0..1). Master is applied to all SFX.
void SetMasterVolumeLevel(float v);
void SetSfxVolumeLevel(float v);
float GetMasterVolumeLevel();
float GetSfxVolumeLevel();

// Persist / restore master + SFX volume across sessions (save/settings.json).
// LoadAudioSettings() is called once at startup after LoadAudioResources();
// SaveAudioSettings() is called by the settings UI whenever a slider changes.
void SaveAudioSettings();
void LoadAudioSettings();

// UI plays immediately, including while the ECS is paused. Updates use wall dt.
void PlayInterfaceSound(SoundId soundId);
void UpdateAudioMix(float dt);
