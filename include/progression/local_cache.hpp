#pragma once
#include <string>
#include "nlohmann/json.hpp"

class LocalCache {
public:
    enum class LoadStatus {
        Uninitialized,
        Missing,
        Loaded,
        Corrupt,
    };

    nlohmann::json meta;
    nlohmann::json originalProfile;

    // Load cache from disk. Returns false if file absent, corrupt, or wrong version.
    bool load();

    // Encrypt and write cache to disk. Creates save/ directory if needed.
    bool save();

    // Delete the cache file and reset in-memory fields.
    void clear();

    bool isLoaded() const { return loaded_; }
    bool hasUsableMeta() const { return loadStatus_ != LoadStatus::Corrupt; }
    bool isSaveBlocked() const { return saveBlocked_; }
    LoadStatus getLoadStatus() const { return loadStatus_; }

    std::string getPath() const { return path_; }
    void setPath(const std::string& path) { path_ = path; }

private:
    std::string path_ = "save/profile.json";
    bool loaded_ = false;
    bool saveBlocked_ = false;
    LoadStatus loadStatus_ = LoadStatus::Uninitialized;
};

extern LocalCache gLocalCache;

// Snapshot-commit-rollback: sets gLocalCache.meta = candidate, calls save(),
// and restores the previous meta on failure. Returns true iff save succeeded.
bool CommitMetaWithRollback(const nlohmann::json& candidate);
