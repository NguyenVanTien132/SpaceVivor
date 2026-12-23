#pragma once

#include "nlohmann/json.hpp"

#include <cstdint>
#include <limits>

inline constexpr int kMaxProgressionEC = std::numeric_limits<int>::max() / 2;

int ClampProgressionEC(std::int64_t value);

void EnsureProgressionMetaShape(nlohmann::json& meta);
nlohmann::json BuildMetaJsonFromProfile(const nlohmann::json& profile);
nlohmann::json BuildProfileJsonFromMeta(const nlohmann::json& meta, const nlohmann::json& baseProfile);
