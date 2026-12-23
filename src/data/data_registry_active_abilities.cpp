#include "data/data_registry.hpp"
#include "data/json_utils.hpp"

#include <cmath>
#include <iostream>

namespace {
// Reads obj[key] into out; returns false (and reports) when it is outside [lo, hi].
bool readRange(const nlohmann::json& obj, const char* section, const char* key, float lo, float hi, float& out) {
    const float value = obj.value(key, out);
    if (!std::isfinite(value) || value < lo || value > hi) {
        std::cerr << "[DataRegistry] ERROR: active_abilities." << section << '.' << key << " out of range [" << lo
                  << ", " << hi << "]\n";
        return false;
    }
    out = value;
    return true;
}

const nlohmann::json& section(const nlohmann::json& root, const char* name) {
    static const nlohmann::json empty = nlohmann::json::object();
    return root.contains(name) && root[name].is_object() ? root[name] : empty;
}
} // namespace

bool DataRegistry::loadActiveAbilities(const std::string& path) {
    nlohmann::json root;
    if (!ReadOptionalJsonFile(path, root, "DataRegistry"))
        return false;
    constexpr float kMax = 600.f;

    const auto& oc = section(root, "overclock");
    const auto& tf = section(root, "time_freeze");
    const auto& sp = section(root, "suppression");
    OverclockData& o = activeAbilities_.overclock;
    TimeFreezeData& t = activeAbilities_.timeFreeze;
    SuppressionData& s = activeAbilities_.suppression;

    bool ok = true;
    ok &= readRange(oc, "overclock", "duration", 0.1f, kMax, o.duration);
    ok &= readRange(oc, "overclock", "haste", 1.f, 4.f, o.haste);
    ok &= readRange(oc, "overclock", "cooldown", 0.f, kMax, o.cooldown);
    ok &= readRange(tf, "time_freeze", "duration", 0.1f, kMax, t.duration);
    ok &= readRange(tf, "time_freeze", "boss_damage_taken_mult", 0.f, 1.f, t.bossDamageTakenMult);
    ok &= readRange(tf, "time_freeze", "cooldown", 0.f, kMax, t.cooldown);
    ok &= readRange(sp, "suppression", "duration", 0.1f, kMax, s.duration);
    ok &= readRange(sp, "suppression", "boss_duration_mult", 0.f, 1.f, s.bossDurationMult);
    ok &= readRange(sp, "suppression", "resume_grace_min", 0.f, 10.f, s.resumeGraceMin);
    ok &= readRange(sp, "suppression", "resume_grace_max", 0.f, 10.f, s.resumeGraceMax);
    ok &= readRange(sp, "suppression", "cooldown", 0.f, kMax, s.cooldown);
    if (s.resumeGraceMax < s.resumeGraceMin) {
        std::cerr << "[DataRegistry] ERROR: active_abilities.suppression resume_grace_max < resume_grace_min\n";
        ok = false;
    }
    if (ok)
        std::cout << "[DataRegistry] Loaded active abilities from " << path << '\n';
    return ok;
}
