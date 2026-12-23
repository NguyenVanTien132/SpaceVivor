#include "data/data_registry.hpp"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>

bool DataRegistry::loadAiConfig(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) {
        std::cerr << "[DataRegistry] WARNING: cannot open '" << path << "' (using defaults)\n";
        return true;
    }
    nlohmann::json root;
    try {
        root = nlohmann::json::parse(f);
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] ERROR: malformed JSON in '" << path << "': " << e.what() << '\n';
        return false;
    }
    bool valid = true;
    try {
        if (root.contains("steering") && root["steering"].is_object()) {
            const auto& s = root["steering"];
            aiConfig_.turnRateForceScale = s.value("turn_rate_force_scale", aiConfig_.turnRateForceScale);
            aiConfig_.directSeekDashForceMult =
                s.value("direct_seek_dash_force_mult", aiConfig_.directSeekDashForceMult);
            aiConfig_.seekMinDistance = s.value("seek_min_distance", aiConfig_.seekMinDistance);
            aiConfig_.pursuitInterceptMaxTime =
                s.value("pursuit_intercept_max_time", aiConfig_.pursuitInterceptMaxTime);
            aiConfig_.playerStandstillThreshold =
                s.value("player_standstill_threshold", aiConfig_.playerStandstillThreshold);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad ai_config/steering field: " << e.what() << '\n';
        valid = false;
    }
    try {
        if (root.contains("targeting") && root["targeting"].is_object()) {
            const auto& t = root["targeting"];
            aiConfig_.linemaxRaycastCount = t.value("linemax_raycast_count", aiConfig_.linemaxRaycastCount);
            aiConfig_.largeTargetRadius = t.value("large_target_radius", aiConfig_.largeTargetRadius);
            aiConfig_.largeTargetPriority =
                std::clamp(t.value("large_target_priority", aiConfig_.largeTargetPriority), 0.05f, 1.f);
            aiConfig_.linemaxLargeTargetWeight =
                std::clamp(t.value("linemax_large_target_weight", aiConfig_.linemaxLargeTargetWeight), 1.f, 100.f);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad ai_config/targeting field: " << e.what() << '\n';
        valid = false;
    }
    std::cout << "[DataRegistry] Loaded AI config from " << path << '\n';
    return valid;
}
