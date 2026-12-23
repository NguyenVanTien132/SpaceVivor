#include "data/json_utils.hpp"

#include <fstream>
#include <iostream>

bool ReadJsonFile(const std::string& path, nlohmann::json& out, const char* ownerTag) {
    std::ifstream f(path);
    if (!f.is_open()) {
        std::cerr << "[" << ownerTag << "] ERROR: cannot open '" << path << "'\n";
        return false;
    }
    try {
        out = nlohmann::json::parse(f);
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[" << ownerTag << "] ERROR: malformed JSON in '" << path << "': " << e.what() << '\n';
        return false;
    }
}

bool ReadOptionalJsonFile(const std::string& path, nlohmann::json& out, const char* ownerTag) {
    std::ifstream f(path);
    if (!f.is_open()) {
        std::cerr << "[" << ownerTag << "] WARNING: cannot open '" << path << "' (using defaults)\n";
        out = nlohmann::json::object();
        return true;
    }
    try {
        out = nlohmann::json::parse(f);
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[" << ownerTag << "] ERROR: malformed JSON in '" << path << "': " << e.what() << '\n';
        return false;
    }
}
