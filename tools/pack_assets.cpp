// Build-time tool: packs data/ and assets/ into one blob that is embedded in the
// single-file executable as an RCDATA resource.
//
// Layout (little endian):
//   "SVPK" | u32 version | u64 contentHash | u32 fileCount
//   per file: u16 pathLength | path bytes ('/' separated) | u64 size | bytes
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
constexpr std::uint32_t kPackVersion = 1;

template <typename T>
void put(std::ofstream& out, T value) {
    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
}

std::vector<char> readAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void hashBytes(std::uint64_t& hash, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: pack_assets <project-root> <output> <dir> [<dir>...]\n";
        return 2;
    }
    const fs::path root = argv[1];
    const fs::path output = argv[2];

    std::vector<std::string> files;
    for (int i = 3; i < argc; ++i) {
        const fs::path dir = root / argv[i];
        if (!fs::is_directory(dir)) {
            std::cerr << "pack_assets: missing directory " << dir << "\n";
            return 1;
        }
        for (const auto& entry : fs::recursive_directory_iterator(dir)) {
            if (entry.is_regular_file())
                files.push_back(fs::relative(entry.path(), root).generic_string());
        }
    }
    std::sort(files.begin(), files.end());

    std::uint64_t hash = 14695981039346656037ull;
    std::vector<std::vector<char>> contents;
    contents.reserve(files.size());
    for (const std::string& rel : files) {
        contents.push_back(readAll(root / rel));
        hashBytes(hash, rel.data(), rel.size());
        hashBytes(hash, contents.back().data(), contents.back().size());
    }

    fs::create_directories(output.parent_path());
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::cerr << "pack_assets: cannot write " << output << "\n";
        return 1;
    }
    out.write("SVPK", 4);
    put<std::uint32_t>(out, kPackVersion);
    put<std::uint64_t>(out, hash);
    put<std::uint32_t>(out, static_cast<std::uint32_t>(files.size()));
    for (std::size_t i = 0; i < files.size(); ++i) {
        put<std::uint16_t>(out, static_cast<std::uint16_t>(files[i].size()));
        out.write(files[i].data(), static_cast<std::streamsize>(files[i].size()));
        put<std::uint64_t>(out, contents[i].size());
        out.write(contents[i].data(), static_cast<std::streamsize>(contents[i].size()));
    }
    std::cout << "pack_assets: " << files.size() << " files -> " << output << "\n";
    return out ? 0 : 1;
}
