#include "data/file_watcher.hpp"

// Entire implementation is dev-tool only.
#ifdef SPACEVIVOR_DEVTOOL

#include <iostream>

FileWatcher gFileWatcher;

bool FileWatcher::isWatchedFile(const std::filesystem::path& path) {
    const auto ext = path.extension().string();
    return ext == ".json";
}

bool FileWatcher::scanSnapshot(const std::filesystem::path& dir,
                               std::unordered_map<std::string, std::filesystem::file_time_type>& snapshot) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec))
        return !ec;

    for (std::filesystem::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        if (!entry.is_regular_file(ec))
            continue;
        if (ec || !isWatchedFile(entry.path()))
            continue;

        const auto time = entry.last_write_time(ec);
        if (ec)
            break;
        snapshot[entry.path().lexically_relative(dir).generic_string()] = time;
    }
    return !ec;
}

void FileWatcher::init(const std::string& dir) {
    watchDir_ = std::filesystem::path(dir);
    initialized_ = true;
    takeSnapshot();
    std::cout << "[FileWatcher] Watching " << watchDir_.string() << '\n';
}

std::vector<std::string> FileWatcher::tick(float dt) {
    timeSinceReload_ += dt;
    pollTimer_ += dt;
    if (pollTimer_ < kCheckInterval)
        return {};
    pollTimer_ = 0.f;

    std::vector<std::string> changed;

    std::unordered_map<std::string, std::filesystem::file_time_type> current;
    if (!scanSnapshot(watchDir_, current))
        return changed;

    for (const auto& [key, time] : current) {
        const auto previous = snapshot_.find(key);
        if (previous == snapshot_.end() || previous->second != time) {
            changed.push_back((watchDir_ / key).generic_string());
        }
    }
    for (const auto& [key, time] : snapshot_) {
        (void)time;
        if (current.find(key) == current.end()) {
            changed.push_back((watchDir_ / key).generic_string());
        }
    }
    snapshot_ = std::move(current);

    if (!changed.empty()) {
        timeSinceReload_ = 0.f;
    }
    return changed;
}

void FileWatcher::takeSnapshot() {
    std::unordered_map<std::string, std::filesystem::file_time_type> snapshot;
    if (scanSnapshot(watchDir_, snapshot))
        snapshot_ = std::move(snapshot);
}

#endif // SPACEVIVOR_DEVTOOL
