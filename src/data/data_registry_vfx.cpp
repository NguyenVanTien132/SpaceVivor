#include "data/data_registry.hpp"
#include "data/json_utils.hpp"

#include <algorithm>
#include <iostream>

bool DataRegistry::loadVFXConfig(const std::string& path) {
    nlohmann::json root;
    if (!ReadOptionalJsonFile(path, root, "DataRegistry"))
        return false;
    auto clampU8 = [](int v) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(v, 0, 255));
    };
    try {
        if (root.contains("screen_shake") && root["screen_shake"].is_object()) {
            const auto& ss = root["screen_shake"];
            if (ss.contains("contact") && ss["contact"].is_object()) {
                vfx_.contactShakeMag = ss["contact"].value("magnitude", vfx_.contactShakeMag);
                vfx_.contactShakeDur = ss["contact"].value("duration", vfx_.contactShakeDur);
            }
            if (ss.contains("enemy_death") && ss["enemy_death"].is_object()) {
                vfx_.enemyDeathShakeMag = ss["enemy_death"].value("magnitude", vfx_.enemyDeathShakeMag);
                vfx_.enemyDeathShakeDur = ss["enemy_death"].value("duration", vfx_.enemyDeathShakeDur);
            }
            if (ss.contains("boss_death") && ss["boss_death"].is_object()) {
                vfx_.bossDeathShakeMag = ss["boss_death"].value("magnitude", vfx_.bossDeathShakeMag);
                vfx_.bossDeathShakeDur = ss["boss_death"].value("duration", vfx_.bossDeathShakeDur);
            }
        }
        vfx_.hitStopDuration = root.value("hit_stop_duration", vfx_.hitStopDuration);
        vfx_.heavyKillHitStop = root.value("heavy_kill_hit_stop", vfx_.heavyKillHitStop);
        vfx_.heavyKillHitStopCooldown = root.value("heavy_kill_hit_stop_cooldown", vfx_.heavyKillHitStopCooldown);
        vfx_.bossDeathHitStop = root.value("boss_death_hit_stop", vfx_.bossDeathHitStop);
        if (root.contains("player_death_particles") && root["player_death_particles"].is_object()) {
            const auto& p = root["player_death_particles"];
            vfx_.playerDeathR = clampU8(p.value("r", (int)vfx_.playerDeathR));
            vfx_.playerDeathG = clampU8(p.value("g", (int)vfx_.playerDeathG));
            vfx_.playerDeathB = clampU8(p.value("b", (int)vfx_.playerDeathB));
            vfx_.playerDeathShockwaveRadius =
                std::max(0.f, p.value("shockwave_radius", vfx_.playerDeathShockwaveRadius));
            vfx_.playerDeathShockwaveLifetime =
                std::max(0.01f, p.value("shockwave_lifetime", vfx_.playerDeathShockwaveLifetime));
            vfx_.playerDeathShakeMag = std::max(0.f, p.value("shake_magnitude", vfx_.playerDeathShakeMag));
            vfx_.playerDeathShakeDur = std::max(0.f, p.value("shake_duration", vfx_.playerDeathShakeDur));
        }
        if (root.contains("player_death_transition") && root["player_death_transition"].is_object()) {
            const auto& transition = root["player_death_transition"];
            vfx_.playerDeathDriftDuration =
                std::max(0.f, transition.value("drift_duration", vfx_.playerDeathDriftDuration));
            vfx_.playerDeathFadeDuration =
                std::max(0.01f, transition.value("fade_duration", vfx_.playerDeathFadeDuration));
        }
        if (root.contains("weapon_pickup_visual") && root["weapon_pickup_visual"].is_object()) {
            const auto& wp = root["weapon_pickup_visual"];
            vfx_.weaponPickupRadius = wp.value("radius", vfx_.weaponPickupRadius);
            vfx_.weaponPickupR = clampU8(wp.value("r", (int)vfx_.weaponPickupR));
            vfx_.weaponPickupG = clampU8(wp.value("g", (int)vfx_.weaponPickupG));
            vfx_.weaponPickupB = clampU8(wp.value("b", (int)vfx_.weaponPickupB));
        }
        if (root.contains("damage_text") && root["damage_text"].is_object()) {
            const auto& dt = root["damage_text"];
            vfx_.damageTextBaseFont = dt.value("base_font", vfx_.damageTextBaseFont);
            vfx_.damageTextCritScale = dt.value("crit_scale", vfx_.damageTextCritScale);
            vfx_.damageTextCritPopDuration = dt.value("crit_pop_duration", vfx_.damageTextCritPopDuration);
            if (dt.contains("crit_color") && dt["crit_color"].is_object()) {
                const auto& c = dt["crit_color"];
                vfx_.critTextR = clampU8(c.value("r", (int)vfx_.critTextR));
                vfx_.critTextG = clampU8(c.value("g", (int)vfx_.critTextG));
                vfx_.critTextB = clampU8(c.value("b", (int)vfx_.critTextB));
            }
            vfx_.damageTextLifetime = dt.value("lifetime", vfx_.damageTextLifetime);
            vfx_.damageTextVelocityXRange = dt.value("velocity_x_range", vfx_.damageTextVelocityXRange);
            vfx_.damageTextVelocityYBase = dt.value("velocity_y_base", vfx_.damageTextVelocityYBase);
            vfx_.damageTextVelocityYVariance = dt.value("velocity_y_variance", vfx_.damageTextVelocityYVariance);
            if (dt.contains("player_hit_color") && dt["player_hit_color"].is_object()) {
                const auto& c = dt["player_hit_color"];
                vfx_.playerDmgTextR = clampU8(c.value("r", (int)vfx_.playerDmgTextR));
                vfx_.playerDmgTextG = clampU8(c.value("g", (int)vfx_.playerDmgTextG));
                vfx_.playerDmgTextB = clampU8(c.value("b", (int)vfx_.playerDmgTextB));
            }
        }
        if (root.contains("level_up") && root["level_up"].is_object()) {
            const auto& lu = root["level_up"];
            vfx_.levelUpShakeMag = lu.value("shake_magnitude", vfx_.levelUpShakeMag);
            vfx_.levelUpShakeDur = lu.value("shake_duration", vfx_.levelUpShakeDur);
        }
        if (root.contains("boss_charge_hit") && root["boss_charge_hit"].is_object()) {
            const auto& bch = root["boss_charge_hit"];
            vfx_.bossChargeHitShakeMag = bch.value("shake_magnitude", vfx_.bossChargeHitShakeMag);
            vfx_.bossChargeHitShakeDur = bch.value("shake_duration", vfx_.bossChargeHitShakeDur);
        }
        if (root.contains("hud") && root["hud"].is_object()) {
            const auto& h = root["hud"];
            vfx_.hpMediumThreshold = h.value("hp_medium_threshold", vfx_.hpMediumThreshold);
            vfx_.hpLowThreshold = h.value("hp_low_threshold", vfx_.hpLowThreshold);
        }
        if (root.contains("gamefeel") && root["gamefeel"].is_object()) {
            const auto& g = root["gamefeel"];
            vfx_.xpBarLerpSpeed = g.value("xp_bar_lerp_speed", vfx_.xpBarLerpSpeed);
        }
        if (root.contains("pickup_glow") && root["pickup_glow"].is_object()) {
            const auto& pg = root["pickup_glow"];
            vfx_.pickupGlowRadiusMult = pg.value("radius_mult", vfx_.pickupGlowRadiusMult);
            vfx_.pickupGlowAlpha = clampU8(pg.value("alpha", (int)vfx_.pickupGlowAlpha));
            vfx_.pickupGlowPulseSpeed = pg.value("pulse_speed", vfx_.pickupGlowPulseSpeed);
            vfx_.pickupGlowPulseAmp = pg.value("pulse_amp", vfx_.pickupGlowPulseAmp);
        }
    } catch (const std::exception& e) {
        std::cerr << "[DataRegistry] WARNING: bad vfx_config field: " << e.what() << '\n';
        return false;
    }
    std::cout << "[DataRegistry] Loaded VFX config from " << path << '\n';
    return true;
}
