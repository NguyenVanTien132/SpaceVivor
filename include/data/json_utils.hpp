#pragma once

#include "nlohmann/json.hpp"

#include <string>

// Required file: ERROR + return false if missing or malformed.
bool ReadJsonFile(const std::string& path, nlohmann::json& out, const char* ownerTag);

// Optional file: WARNING + return true if missing (uses caller defaults); ERROR + return false if malformed.
bool ReadOptionalJsonFile(const std::string& path, nlohmann::json& out, const char* ownerTag);
