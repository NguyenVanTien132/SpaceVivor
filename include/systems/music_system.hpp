#pragma once

// Background music: streamed tracks with volume crossfade driven by game state.
// Separate from audio_system.cpp (one-shot pooled SFX). Music uses raylib's
// Music stream API (decoded on the fly) rather than fully-loaded Sound buffers.

enum class MusicTrack { None = -1, Menu = 0, Gameplay, Boss, Count };

// Load streams listed under the "music" object in data/audio.json. Missing or
// unreadable files are skipped silently so the game still runs without assets.
void LoadMusicResources();

// Free every loaded stream. Call before CloseAudioDevice() at shutdown.
void UnloadMusicResources();

// Select the track that should be audible. Crossfade is handled in UpdateMusic.
void SetDesiredMusicTrack(MusicTrack track);

// Pump raylib's stream buffers and advance the crossfade one frame. Call every
// frame after the desired track is set.
void UpdateMusic(float dt);

// Re-apply the SFX/master-linked music volume (0..1). Called by the settings UI.
void SetMusicVolumeLevel(float v);
float GetMusicVolumeLevel();
