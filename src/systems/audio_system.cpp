#include "systems/audio_system.hpp"
#include "systems/music_system.hpp"
#include "core/ecs_world.hpp"
#include "data/data_registry.hpp"
#include "render/camera_state.hpp"
#include "nlohmann/json.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <unordered_map>

namespace {
struct Voice {
    Sound sound{};
    bool alias = false;
    bool active = false;
    float gain = 0.f;
    std::string bus;
};
struct Cue {
    std::vector<Voice> voices;
    size_t lastVariant = 0, variants = 1;
    int perVariant = 1;
    float gain = .5f, cooldown = .05f, remaining = 0.f;
    bool spatial = true;
    uint8_t priority = 128;
    std::string bus = "combat";
};
std::unordered_map<SoundId, Cue> cues;
std::unordered_map<std::string, float> buses;
std::unordered_map<SoundId, int> playbackCounts;
std::vector<AudioEvent> audioEventQueue;
std::mt19937 rng{0x715f};
float master = 1.f, sfx = 1.f, duckTimer = 0.f, duckGain = 1.f;
bool limiterAttached = false;
// Soft limiter: a sample below the knee passes unchanged, a louder one is folded into
// the range above the knee.
constexpr float kLimiterKnee = .80f;
constexpr float kLimiterRange = .18f;
// Raylib's final mixed buffer is interleaved stereo float32. Soft knee has
// unity gain below -1.9 dBFS and asymptotically stays below full scale.
void limitMix(void* buffer, unsigned int frames) {
    auto* samples = static_cast<float*>(buffer);
    for (unsigned int i = 0; i < frames * 2; ++i) {
        const float x = samples[i], magnitude = std::abs(x);
        if (magnitude > kLimiterKnee)
            samples[i] =
                std::copysign(kLimiterKnee + kLimiterRange * std::tanh((magnitude - kLimiterKnee) / kLimiterRange), x);
    }
}
constexpr int kMaxVoices = 24;
constexpr int kBackgroundVoices = 16;
int activeVoices = 0;
float clampVolume(float v) {
    return std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f;
}
float busGain(const std::string& bus) {
    const auto i = buses.find(bus);
    return i == buses.end() ? 1.f : i->second;
}
bool foreground(const std::string& bus) {
    return bus == "warning" || bus == "player" || bus == "ui" || bus == "reward";
}
bool play(SoundId id, float volume, float x, float y, bool interface = false) {
    auto i = cues.find(id);
    if (i == cues.end())
        return false;
    auto& cue = i->second;
    if (cue.remaining > 0.f || cue.voices.empty())
        return false;
    int familyActive = 0;
    for (auto& v : cue.voices)
        familyActive += v.active ? 1 : 0;
    if (familyActive >= cue.perVariant)
        return false;
    float attenuation = 1.f, pan = .5f;
    if (cue.spatial && !interface) {
        const float dx = x - gCameraState.camera.target.x;
        const float dy = y - gCameraState.camera.target.y;
        const float distance = std::hypot(dx, dy);
        const float range = std::max(1.f, gDataRegistry.getAudioConfig().maxHearDist);
        if (distance >= range)
            return false;
        attenuation = std::pow(1.f - distance / range, 1.25f);
        pan = std::clamp(.5f - dx / range * .4f, .1f, .9f);
    }
    if (activeVoices >= kMaxVoices || (!foreground(cue.bus) && activeVoices >= kBackgroundVoices))
        return false;
    size_t variant = 0;
    if (cue.variants > 1) {
        std::uniform_int_distribution<size_t> choose(1, cue.variants - 1);
        variant = (cue.lastVariant + choose(rng)) % cue.variants;
    }
    Voice* selected = nullptr;
    for (size_t attempt = 0; attempt < cue.variants && !selected; ++attempt) {
        const size_t candidate = (variant + attempt) % cue.variants;
        for (int v = 0; v < cue.perVariant; ++v) {
            auto& voice = cue.voices[candidate * cue.perVariant + v];
            if (!voice.active) {
                selected = &voice;
                variant = candidate;
                break;
            }
        }
    }
    if (!selected)
        return false; // Drop saturated chatter without hard-cutting a voice.
    cue.lastVariant = variant;
    cue.remaining = cue.cooldown;
    if (cue.bus == "warning" || id == SoundID::kPlayerHit || id == SoundID::kLevelUp)
        duckTimer = std::max(duckTimer, gDataRegistry.getAudioConfig().duckDuration);
    selected->gain = clampVolume(volume) * cue.gain * busGain(cue.bus) * attenuation;
    selected->bus = cue.bus;
    std::uniform_real_distribution<float> pitch(.986f, 1.014f);
    SetSoundPitch(selected->sound, cue.bus == "warning" || cue.bus == "ui" ? 1.f : pitch(rng));
    SetSoundPan(selected->sound, pan);
    SetSoundVolume(selected->sound, selected->gain * sfx * (foreground(cue.bus) ? 1.f : duckGain));
    PlaySound(selected->sound);
    selected->active = true;
    ++activeVoices;
    ++playbackCounts[id];
    return true;
}
} // namespace

AudioDebugStats gAudioDebugStats{};
void EmitAudioEvent(SoundId id, float volume, float x, float y, uint8_t priority) {
    const auto found = cues.find(id);
    if (found != cues.end()) {
        if (found->second.remaining > 0.f)
            return;
        priority = std::min(priority, found->second.priority);
    }
    const size_t maxQueue = static_cast<size_t>(std::clamp(gDataRegistry.getAudioConfig().poolSize, 16, 512));
    if (audioEventQueue.size() >= maxQueue || (audioEventQueue.size() >= maxQueue - 16 && priority > 64)) {
        ++gAudioDebugStats.droppedEvents;
        return;
    }
    audioEventQueue.push_back({id, volume, 1.f, priority, x, y});
}
void PlayInterfaceSound(SoundId id) {
    play(id, 1.f, 0.f, 0.f, true);
}
void UpdateAudioMix(float dt) {
    dt = std::clamp(dt, 0.f, .25f);
    duckTimer = std::max(0.f, duckTimer - dt);
    const float target = duckTimer > 0.f ? gDataRegistry.getAudioConfig().duckLevel : 1.f;
    duckGain += (target - duckGain) * (1.f - std::exp(-dt / (target < duckGain ? .02f : .22f)));
    int active = 0;
    for (auto& pair : cues) {
        pair.second.remaining = std::max(0.f, pair.second.remaining - dt);
        for (auto& v : pair.second.voices)
            if (v.active) {
                v.active = IsSoundPlaying(v.sound);
                if (!v.active)
                    continue;
                ++active;
                SetSoundVolume(v.sound, v.gain * sfx * (foreground(v.bus) ? 1.f : duckGain));
            }
    }
    gAudioDebugStats.duckTimer = duckTimer;
    gAudioDebugStats.isDucking = duckTimer > 0.f;
    gAudioDebugStats.activeVoices = active;
    activeVoices = active;
    gAudioDebugStats.peakVoices = std::max(gAudioDebugStats.peakVoices, active);
}
void ResetAudioSystemState(flecs::world&) {
    audioEventQueue.clear();
    duckTimer = 0.f;
    duckGain = 1.f;
    for (auto& pair : cues) {
        pair.second.remaining = 0.f;
        for (auto& v : pair.second.voices) {
            StopSound(v.sound);
            v.active = false;
        }
    }
    activeVoices = 0;
}
void SetMasterVolumeLevel(float v) {
    master = clampVolume(v);
    SetMasterVolume(master);
}
void SetSfxVolumeLevel(float v) {
    sfx = clampVolume(v);
}
float GetMasterVolumeLevel() {
    return master;
}
float GetSfxVolumeLevel() {
    return sfx;
}
void LoadAudioResources(flecs::world&) {
    UnloadAudioResources();
    if (IsAudioDeviceReady()) {
        AttachAudioMixedProcessor(limitMix);
        limiterAttached = true;
    }
    std::ifstream f("data/audio.json");
    if (!f)
        return;
    try {
        nlohmann::json j;
        f >> j;
        const auto busJson = j.value("buses", nlohmann::json::object());
        for (auto& item : busJson.items())
            buses[item.key()] = clampVolume(item.value().get<float>());
        const auto soundJson = j.value("sounds", nlohmann::json::object());
        for (auto& item : soundJson.items()) {
            Cue cue;
            std::vector<std::string> paths;
            if (item.value().is_string())
                paths.push_back(item.value().get<std::string>());
            else {
                const auto& c = item.value();
                paths = c.at("variants").get<std::vector<std::string>>();
                cue.gain = clampVolume(c.value("gain", .5f));
                cue.bus = c.value("bus", std::string("combat"));
                cue.spatial = c.value("spatial", true);
                cue.cooldown = std::max(0.f, c.value("cooldown", .05f));
                cue.priority = static_cast<uint8_t>(std::clamp(c.value("priority", 128), 0, 255));
                cue.perVariant = std::clamp(c.value("voices", 2), 1, 4);
            }
            for (const auto& path : paths) {
                if (!FileExists(path.c_str())) {
                    std::cerr << "[Audio] missing " << path << '\n';
                    continue;
                }
                Sound sound = LoadSound(path.c_str());
                if (!IsSoundValid(sound))
                    continue;
                cue.voices.push_back({sound, false});
                for (int v = 1; v < cue.perVariant; ++v)
                    cue.voices.push_back({LoadSoundAlias(sound), true});
            }
            cue.variants = cue.voices.size() / cue.perVariant;
            if (cue.variants)
                cues.emplace(fnv1a(item.key().c_str()), std::move(cue));
        }
        std::cout << "[Audio] " << cues.size() << " sound cues loaded\n";
    } catch (const std::exception& ex) {
        std::cerr << "[Audio] " << ex.what() << '\n';
    }
}
void UnloadAudioResources() {
    if (limiterAttached) {
        DetachAudioMixedProcessor(limitMix);
        limiterAttached = false;
    }
    for (auto& pair : cues)
        for (auto& v : pair.second.voices)
            if (v.alias)
                UnloadSoundAlias(v.sound);
    for (auto& pair : cues)
        for (auto& v : pair.second.voices)
            if (!v.alias)
                UnloadSound(v.sound);
    cues.clear();
    buses.clear();
    activeVoices = 0;
}
void RegisterAudioSystem(flecs::world& world) {
    audioEventQueue.clear();
    const int capacity = std::clamp(gDataRegistry.getAudioConfig().poolSize, 16, 512);
    audioEventQueue.reserve(capacity);
    world.system("AudioProcessSystem").kind(PhaseAudio).run([](flecs::iter&) {
        if (audioEventQueue.empty()) {
            gAudioDebugStats.processed = 0;
            gAudioDebugStats.culled = 0;
            gAudioDebugStats.poolIdle = std::clamp(gDataRegistry.getAudioConfig().poolSize, 16, 512);
            return;
        }
        std::stable_sort(audioEventQueue.begin(), audioEventQueue.end(),
                         [](const AudioEvent& a, const AudioEvent& b) { return a.priority < b.priority; });
        int processed = 0, culled = 0;
        for (const auto& ev : audioEventQueue) {
            if (play(ev.soundId, ev.volume, ev.posX, ev.posY))
                ++processed;
            else
                ++culled;
        }
        const int maxQueue = std::clamp(gDataRegistry.getAudioConfig().poolSize, 16, 512);
        gAudioDebugStats.processed = processed;
        gAudioDebugStats.culled = culled;
        gAudioDebugStats.poolIdle = std::max(0, maxQueue - static_cast<int>(audioEventQueue.size()));
        audioEventQueue.clear();
    });
}
// Persist master + SFX volume so audio preferences survive across sessions.
void SaveAudioSettings() {
    nlohmann::json j = nlohmann::json::object();
    std::ifstream input("save/settings.json");
    if (input.is_open()) {
        try {
            input >> j;
        } catch (const std::exception&) {
            j = nlohmann::json::object();
        }
    }
    if (!j.is_object())
        j = nlohmann::json::object();
    j["master"] = master;
    j["sfx"] = sfx;
    j["music"] = GetMusicVolumeLevel();
    // A build run from source has no save/ folder until the first profile save.
    std::error_code ec;
    std::filesystem::create_directories("save", ec);
    std::ofstream f("save/settings.json");
    if (!f.is_open()) {
        std::cerr << "[Audio] cannot write save/settings.json\n";
        return;
    }
    f << j.dump(2);
}

void LoadAudioSettings() {
    std::ifstream f("save/settings.json");
    if (!f.is_open())
        return; // no saved settings yet; keep in-code defaults
    nlohmann::json j;
    try {
        f >> j;
    } catch (const std::exception& ex) {
        std::cerr << "[Audio] save/settings.json parse error: " << ex.what() << "\n";
        return;
    }
    if (j.contains("master") && j["master"].is_number())
        SetMasterVolumeLevel(j["master"].get<float>());
    if (j.contains("sfx") && j["sfx"].is_number())
        SetSfxVolumeLevel(j["sfx"].get<float>());
    if (j.contains("music") && j["music"].is_number())
        SetMusicVolumeLevel(j["music"].get<float>());
}
