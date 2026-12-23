#include "data/data_registry.hpp"
#include "data/json_utils.hpp"

#include <algorithm>
#include <iostream>

bool DataRegistry::loadAudioConfig(const std::string& path) {
    nlohmann::json root;
    if (!ReadOptionalJsonFile(path, root, "DataRegistry"))
        return false;
    try {
        if (root.contains("config") && root["config"].is_object()) {
            const auto& c = root["config"];
            audioConfig_.poolSize = c.value("pool_size", audioConfig_.poolSize);
            audioConfig_.maxConcurrentPerSound =
                std::max(1, c.value("max_concurrent_per_sound", audioConfig_.maxConcurrentPerSound));
            audioConfig_.duckDuration = c.value("duck_duration", audioConfig_.duckDuration);
            audioConfig_.duckLevel = c.value("duck_level", audioConfig_.duckLevel);
            audioConfig_.maxHearDist = c.value("max_hear_dist", audioConfig_.maxHearDist);
            audioConfig_.pitchVariation = c.value("pitch_variation", audioConfig_.pitchVariation);
            audioConfig_.onKillShotVolume = c.value("on_kill_shot_volume", audioConfig_.onKillShotVolume);
            audioConfig_.onKillShotPriority = c.value("on_kill_shot_priority", audioConfig_.onKillShotPriority);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad audio config field: " << e.what() << '\n';
        return false;
    }
    std::cout << "[DataRegistry] Loaded audio config from " << path << '\n';
    return true;
}
