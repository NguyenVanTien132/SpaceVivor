#pragma once

// Dev-tool hot-reload support.
// Without SPACEVIVOR_DEVTOOL this header stays empty for zero runtime overhead.
#ifdef SPACEVIVOR_DEVTOOL

#include <filesystem>
#include <unordered_map>
#include <string>
#include <vector>

// Polls a directory for .json file changes at a fixed interval.
class FileWatcher {
public:
    static constexpr float kCheckInterval = 1.0f; // seconds between polls

    // Begin watching dir; takes an initial snapshot of write times.
    void init(const std::string& dir);

    // Call every frame with the frame delta time.
    // Returns the paths of any watched files changed or deleted since last poll.
    // Returns an empty vector if the poll interval hasn't elapsed yet.
    std::vector<std::string> tick(float dt);

    float timeSinceLastReload() const { return timeSinceReload_; }
    bool isActive() const { return initialized_; }

private:
    std::filesystem::path watchDir_;
    std::unordered_map<std::string, std::filesystem::file_time_type> snapshot_;
    float pollTimer_ = 0.f;
    float timeSinceReload_ = 0.f;
    bool initialized_ = false;

    static bool isWatchedFile(const std::filesystem::path& path);
    static bool scanSnapshot(const std::filesystem::path& dir,
                             std::unordered_map<std::string, std::filesystem::file_time_type>& snapshot);
    void takeSnapshot();
};

extern FileWatcher gFileWatcher;

#endif // SPACEVIVOR_DEVTOOL
