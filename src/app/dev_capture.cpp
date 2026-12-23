#include "dev_capture.hpp"

#include "ui/game_state.hpp"

#include <raylib.h>
#include <rlgl.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
struct FrameSample {
    float frameMs, workMs;
    int state;
};

std::string gFrameLogPath;
std::vector<FrameSample> gSamples;
std::chrono::steady_clock::time_point gFrameStart;
std::string gRequestedName;
} // namespace

void DevCaptureInit(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--frame-log")
            gFrameLogPath = argv[i + 1];
}

void DevCaptureFrameStart() {
    gFrameStart = std::chrono::steady_clock::now();
}

void DevCaptureBeforePresent() {
    if (!gFrameLogPath.empty()) {
        // work_ms is CPU-side time up to the swap; frame_ms includes the vsync wait.
        const std::chrono::duration<float, std::milli> work = std::chrono::steady_clock::now() - gFrameStart;
        gSamples.push_back({GetFrameTime() * 1000.f, work.count(), static_cast<int>(gGameState.getState())});
    }
    char path[128];
    if (!gRequestedName.empty()) {
        std::snprintf(path, sizeof path, "out/capture/%s.png", gRequestedName.c_str());
        gRequestedName.clear();
    } else if (IsKeyPressed(KEY_F10)) {
        for (int n = 0;; ++n) {
            std::snprintf(path, sizeof path, "out/capture/shot-%03d.png", n);
            if (!std::filesystem::exists(path))
                break;
        }
    } else {
        return;
    }
    std::filesystem::create_directories("out/capture");
    // LoadImageFromScreen multiplies by the DPI scale and reads outside the framebuffer.
    Image frame{rlReadScreenPixels(GetRenderWidth(), GetRenderHeight()), GetRenderWidth(), GetRenderHeight(), 1,
                PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    ExportImage(frame, path);
    UnloadImage(frame);
    TraceLog(LOG_INFO, "[DevCapture] saved %s", path);
}

void DevCaptureRequest(const char* name) {
    gRequestedName = name;
}

void DevCaptureShutdown() {
    if (gFrameLogPath.empty())
        return;
    std::ofstream out(gFrameLogPath);
    out << "frame,frame_ms,work_ms,state\n";
    for (size_t i = 0; i < gSamples.size(); ++i)
        out << i << ',' << gSamples[i].frameMs << ',' << gSamples[i].workMs << ',' << gSamples[i].state << '\n';
}
