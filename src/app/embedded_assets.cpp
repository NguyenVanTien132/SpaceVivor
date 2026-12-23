#include "app/embedded_assets.hpp"

#include <iostream>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

void ReportFatalStartupError(const std::string& message) {
    std::cerr << "[main] ERROR: " << message << '\n';
    MessageBoxA(nullptr, message.c_str(), "SpaceVivor", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}

#ifdef SPACEVIVOR_EMBEDDED_ASSETS

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace {
constexpr int kPackResourceId = 1;
constexpr std::uint32_t kPackVersion = 1;
constexpr const char* kAppDirName = "SpaceVivor";
constexpr const char* kVersionMarker = ".pack_hash";

struct PackView {
    const unsigned char* begin = nullptr;
    const unsigned char* end = nullptr;
};

bool FindPack(PackView& view) {
    HRSRC info = FindResourceW(nullptr, MAKEINTRESOURCEW(kPackResourceId), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!info)
        return false;
    HGLOBAL handle = LoadResource(nullptr, info);
    if (!handle)
        return false;
    const DWORD size = SizeofResource(nullptr, info);
    view.begin = static_cast<const unsigned char*>(LockResource(handle));
    view.end = view.begin ? view.begin + size : nullptr;
    return view.begin != nullptr;
}

template <typename T> bool Read(const unsigned char*& cursor, const unsigned char* end, T& out) {
    if (static_cast<std::size_t>(end - cursor) < sizeof(T))
        return false;
    std::memcpy(&out, cursor, sizeof(T));
    cursor += sizeof(T);
    return true;
}

fs::path UserDataRoot() {
    for (const wchar_t* variable : {L"LOCALAPPDATA", L"APPDATA", L"TEMP"}) {
        wchar_t* value = nullptr;
        std::size_t length = 0;
        if (_wdupenv_s(&value, &length, variable) == 0 && value) {
            const fs::path base(value);
            free(value);
            if (!base.empty())
                return base / kAppDirName;
        }
    }
    return fs::temp_directory_path() / kAppDirName;
}

bool ReadMarker(const fs::path& path, std::uint64_t& hash) {
    std::ifstream in(path);
    return static_cast<bool>(in >> hash);
}

bool Extract(const unsigned char* cursor, const unsigned char* end, std::uint32_t fileCount, const fs::path& root) {
    for (std::uint32_t i = 0; i < fileCount; ++i) {
        std::uint16_t pathLength = 0;
        std::uint64_t size = 0;
        if (!Read(cursor, end, pathLength) || static_cast<std::size_t>(end - cursor) < pathLength)
            return false;
        const std::string relative(reinterpret_cast<const char*>(cursor), pathLength);
        cursor += pathLength;
        if (!Read(cursor, end, size) || static_cast<std::uint64_t>(end - cursor) < size)
            return false;

        const fs::path target = root / fs::u8path(relative);
        fs::create_directories(target.parent_path());
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out.write(reinterpret_cast<const char*>(cursor), static_cast<std::streamsize>(size));
        if (!out)
            return false;
        cursor += size;
    }
    return true;
}
} // namespace

bool PrepareEmbeddedWorkingDir() {
    PackView view;
    if (!FindPack(view)) {
        ReportFatalStartupError("Embedded asset pack missing from executable.");
        return false;
    }

    const unsigned char* cursor = view.begin;
    char magic[4] = {};
    std::uint32_t version = 0;
    std::uint64_t hash = 0;
    std::uint32_t fileCount = 0;
    if (!Read(cursor, view.end, magic) || std::memcmp(magic, "SVPK", 4) != 0 || !Read(cursor, view.end, version) ||
        version != kPackVersion || !Read(cursor, view.end, hash) || !Read(cursor, view.end, fileCount)) {
        ReportFatalStartupError("Embedded asset pack is corrupt.");
        return false;
    }

    try {
        const fs::path root = UserDataRoot();
        const fs::path marker = root / kVersionMarker;
        std::uint64_t installed = 0;
        const bool upToDate = ReadMarker(marker, installed) && installed == hash && fs::is_directory(root / "data") &&
                              fs::is_directory(root / "assets");
        if (!upToDate) {
            // save/ stays untouched so progression and settings survive updates.
            std::error_code ignored;
            fs::remove_all(root / "data", ignored);
            fs::remove_all(root / "assets", ignored);
            fs::remove(marker, ignored);
            fs::create_directories(root);
            if (!Extract(cursor, view.end, fileCount, root)) {
                ReportFatalStartupError("Failed to unpack game files into " + root.string());
                return false;
            }
            std::ofstream(marker) << hash;
        }
        fs::create_directories(root / "save");
        fs::current_path(root);
        return true;
    } catch (const std::exception& error) {
        ReportFatalStartupError(std::string("Embedded asset setup failed: ") + error.what());
        return false;
    }
}

#else

bool PrepareEmbeddedWorkingDir() {
    return false;
}

#endif
