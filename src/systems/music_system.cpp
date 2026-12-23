#include "systems/music_system.hpp"
#include "systems/audio_system.hpp"

#include "raylib.h"
#include "nlohmann/json.hpp"

#include <array>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <string>

namespace {

struct TrackSlot {
    Music music{};
    bool loaded = false;
    float gain = 0.f;
};

std::array<TrackSlot, static_cast<size_t>(MusicTrack::Count)> gTracks{};

MusicTrack gDesired = MusicTrack::None;
float gMusicVolume = 0.6f; // user-facing music level, multiplies the fade gain

// Seconds for a full fade in or out. One shared rate keeps the swap symmetric.
constexpr float kFadeSpeed = 1.5f;
constexpr float kMusicDuckGain = .40f; // music level while a warning or level-up cue ducks it
constexpr float kMusicBaseGain = .52f; // keeps the music under the sound effects at full volume

// Maps the "music" JSON keys to enum slots. Keys absent from the file leave
// that slot unloaded (silent), which is the graceful no-asset path.
const char* TrackKey(MusicTrack t) {
    switch (t) {
    case MusicTrack::Menu:
        return "menu";
    case MusicTrack::Gameplay:
        return "gameplay";
    case MusicTrack::Boss:
        return "boss";
    default:
        return nullptr;
    }
}

} // namespace

void LoadMusicResources() {
    std::ifstream f("data/audio.json");
    if (!f.is_open()) {
        std::cerr << "[Music] data/audio.json not found; no background music\n";
        return;
    }

    nlohmann::json j;
    try {
        f >> j;
    } catch (const std::exception& ex) {
        std::cerr << "[Music] data/audio.json parse error: " << ex.what() << "\n";
        return;
    }

    if (!j.contains("music") || !j["music"].is_object()) {
        std::cout << "[Music] no \"music\" section in audio.json; running without music\n";
        return;
    }

    const auto musicJson = j.value("music", nlohmann::json::object());
    int loaded = 0;
    for (int i = 0; i < static_cast<int>(MusicTrack::Count); ++i) {
        const MusicTrack track = static_cast<MusicTrack>(i);
        const char* key = TrackKey(track);
        if (!key || !musicJson.contains(key) || !musicJson[key].is_string())
            continue;

        const std::string path = musicJson[key].get<std::string>();
        if (!FileExists(path.c_str())) {
            std::cout << "[Music] skipped " << path << " (not found)\n";
            continue;
        }

        Music m = LoadMusicStream(path.c_str());
        if (!IsMusicValid(m)) {
            std::cerr << "[Music] skipped " << path << " (LoadMusicStream failed)\n";
            continue;
        }
        m.looping = true;
        gTracks[i].music = m;
        gTracks[i].loaded = true;
        ++loaded;
    }

    std::cout << "[Music] LoadMusicResources: " << loaded << " track(s) loaded\n";
}

void UnloadMusicResources() {
    for (auto& slot : gTracks) {
        if (slot.loaded) {
            UnloadMusicStream(slot.music);
            slot.loaded = false;
        }
    }
    gDesired = MusicTrack::None;
    for (auto& slot : gTracks)
        slot.gain = 0.f;
}

void SetDesiredMusicTrack(MusicTrack track) {
    gDesired = track;
}

void SetMusicVolumeLevel(float v) {
    if (v < 0.f)
        v = 0.f;
    if (v > 1.f)
        v = 1.f;
    gMusicVolume = v;
}

float GetMusicVolumeLevel() {
    return gMusicVolume;
}

void UpdateMusic(float dt) {
    // Both streams remain serviced through the overlap: a real crossfade.
    static float duck = 1.f;
    const float targetDuck = gAudioDebugStats.isDucking ? kMusicDuckGain : 1.f;
    duck += (targetDuck - duck) * (1.f - std::exp(-dt / .16f));
    for (size_t i = 0; i < gTracks.size(); ++i) {
        auto& slot = gTracks[i];
        if (!slot.loaded)
            continue;
        const bool wanted = static_cast<MusicTrack>(i) == gDesired;
        if (wanted && !IsMusicStreamPlaying(slot.music)) {
            SetMusicVolume(slot.music, 0.f);
            PlayMusicStream(slot.music);
        }
        slot.gain = std::clamp(slot.gain + (wanted ? 1.f : -1.f) * kFadeSpeed * dt, 0.f, 1.f);
        SetMusicVolume(slot.music, slot.gain * gMusicVolume * duck * kMusicBaseGain);
        if (IsMusicStreamPlaying(slot.music)) {
            UpdateMusicStream(slot.music);
            if (!wanted && slot.gain <= 0.f)
                StopMusicStream(slot.music);
        }
    }
}
