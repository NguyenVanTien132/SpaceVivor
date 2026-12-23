#include "progression/local_cache.hpp"
#include "progression/progression_json.hpp"
#include "progression/tech_tree.hpp"
#include <fstream>
#include <iostream>
#include <filesystem>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

LocalCache gLocalCache;
TechTreeBonusState gTechTreeBonuses;

namespace {
bool CommitTempFile(const std::filesystem::path& tmp, const std::filesystem::path& destination, std::error_code& ec) {
#ifdef _WIN32
    // std::filesystem::rename does not replace an existing destination on
    // Windows. MoveFileExW gives us the intended atomic-ish same-volume replace
    // semantics while WRITE_THROUGH asks the OS to flush the move before return.
    // Retrying with backoff handles transient Windows sharing locks (antivirus/indexers).
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (MoveFileExW(tmp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            ec.clear();
            return true;
        }
        const DWORD err = GetLastError();
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION) {
            ec = std::error_code(static_cast<int>(err), std::system_category());
            return false;
        }
        Sleep(10);
    }
    ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
    return false;
#else
    std::filesystem::rename(tmp, destination, ec);
    return !ec;
#endif
}
} // namespace

bool LocalCache::load() {
    loaded_ = false;
    saveBlocked_ = false;
    loadStatus_ = LoadStatus::Uninitialized;
    std::ifstream f(path_);
    if (!f) {
        meta = nlohmann::json::object();
        originalProfile = nlohmann::json::object();
        loadStatus_ = LoadStatus::Missing;
        return false;
    }

    nlohmann::json j;
    try {
        f >> j;
    } catch (const std::exception& e) {
        std::cerr << "[LocalCache] JSON parse error: " << e.what() << "\n";
        // Release the read handle before touching the file: Windows refuses to
        // rename a file that still has an open handle, which would otherwise
        // leave the corrupt profile in place and permanently block saving.
        f.close();
        std::error_code ec;
        const std::filesystem::path src(path_);
        const std::filesystem::path backup = src.string() + ".corrupt";
        std::filesystem::remove(backup, ec);
        ec.clear();
        std::filesystem::rename(src, backup, ec);
        if (!ec) {
            std::cerr << "[LocalCache] Corrupt profile quarantined to " << backup.string() << "\n";
        } else {
            std::cerr << "[LocalCache] Failed to quarantine corrupt profile: " << ec.message() << "\n";
        }
        meta = nlohmann::json::object();
        originalProfile = nlohmann::json::object();
        saveBlocked_ = true;
        loadStatus_ = LoadStatus::Corrupt;
        return false;
    }

    originalProfile = j;
    meta = BuildMetaJsonFromProfile(j);
    f.close();

    loaded_ = true;
    loadStatus_ = LoadStatus::Loaded;
    if (BuildProfileJsonFromMeta(meta, originalProfile) != originalProfile && !save()) {
        std::cerr << "[LocalCache] Failed to persist profile migration\n";
    }
    std::cout << "[LocalCache] Loaded profile.json successfully\n";
    return true;
}

bool LocalCache::save() {
    if (saveBlocked_) {
        std::cerr << "[LocalCache] Save blocked: last load detected a corrupt profile\n";
        return false;
    }
    // Create directory for path_ if it contains subdirectories
    std::filesystem::path p(path_);
    if (p.has_parent_path()) {
        std::error_code createDirError;
        std::filesystem::create_directories(p.parent_path(), createDirError);
        if (createDirError) {
            std::cerr << "[LocalCache] Cannot create save directory " << p.parent_path() << ": "
                      << createDirError.message() << "\n";
            return false;
        }
    }

    nlohmann::json j = BuildProfileJsonFromMeta(meta, originalProfile);

    // Write to a temp file first, then atomically replace the real profile on
    // Windows. This prevents both mid-write truncation and the second-save
    // failure caused by std::filesystem::rename refusing to overwrite an
    // existing destination on Windows.
    const std::string tmpPath = path_ + ".tmp";
    std::ofstream f(tmpPath, std::ios::trunc);
    if (!f) {
        std::cerr << "[LocalCache] Cannot open " << tmpPath << " for writing\n";
        return false;
    }
    f << j.dump(4);
    f.flush(); // explicit flush before close — f.close() failbit unreliable on MSVC
    std::error_code ec;
    if (!f) {
        std::cerr << "[LocalCache] Flush to " << tmpPath << " failed\n";
        std::filesystem::remove(tmpPath, ec);
        return false;
    }
    f.close();
    if (!f) {
        std::cerr << "[LocalCache] Write to " << tmpPath << " failed\n";
        std::filesystem::remove(tmpPath, ec);
        return false;
    }

    if (!CommitTempFile(std::filesystem::path(tmpPath), p, ec)) {
        std::cerr << "[LocalCache] Failed to replace " << path_ << ": " << ec.message() << "\n";
        ec.clear();
        std::filesystem::remove(tmpPath, ec);
        return false;
    }
    originalProfile = j;

    std::cout << "[LocalCache] Saved profile.json successfully\n";
    return true;
}

bool CommitMetaWithRollback(const nlohmann::json& candidate) {
    const nlohmann::json original = gLocalCache.meta;
    gLocalCache.meta = candidate;
    const bool saved = gLocalCache.save();
    if (!saved)
        gLocalCache.meta = original;
    return saved;
}

void LocalCache::clear() {
    meta = nlohmann::json::object();
    originalProfile = nlohmann::json::object();
    loaded_ = false;
    saveBlocked_ = false;
    loadStatus_ = LoadStatus::Uninitialized;
    std::error_code ec;
    std::filesystem::remove(path_, ec);
    std::cout << "[LocalCache] Cleared\n";
}
