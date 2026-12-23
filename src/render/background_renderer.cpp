#include "render/background_renderer.hpp"
#include "render/display_canvas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>

namespace {
constexpr int kVariants = 3;
constexpr std::array<const char*, kVariants> kNebulaPaths = {"assets/art/background/nebula-violet.png",
                                                             "assets/art/background/nebula-teal.png",
                                                             "assets/art/background/nebula-indigo.png"};
constexpr const char* kStarPath = "assets/art/background/stars.png";
// Star sheet: 4 twinkle frames of 256x256 in a 2x2 grid.
constexpr int kStarTile = 256, kStarFrames = 4, kStarColumns = 2;
constexpr float kStarFps = 2.f;
constexpr float kGridW = static_cast<float>(DisplayCanvas::kPixelGridWidth);
constexpr float kGridH = static_cast<float>(DisplayCanvas::kPixelGridHeight);
// Backdrop landmarks (planets, stars, dead hulls): one hashed slot per cell of a slow parallax plane. They are dim,
// outline-free and far larger than anything in play, and they move slower than the near stars, so they read as scenery.
constexpr std::array<const char*, 8> kObjectPaths = {
    "assets/art/background/objects/planet_rock.png",  "assets/art/background/objects/planet_ocean.png",
    "assets/art/background/objects/planet_gas.png",   "assets/art/background/objects/star_red.png",
    "assets/art/background/objects/star_blue.png",    "assets/art/background/objects/wreck_hull.png",
    "assets/art/background/objects/wreck_ring.png",   "assets/art/background/objects/wreck_spar.png"};
constexpr float kObjectParallax = .12f, kObjectCell = 560.f, kObjectMargin = 100.f;
constexpr uint32_t kObjectChancePercent = 42;
// Texels of star drift per texel of camera travel, far then near layer.
constexpr float kFarParallax = .08f, kNearParallax = .22f;
// World units per texel is 1/zoom; the grid is fixed at zoom 0.5.
constexpr float kTexelsPerUnit = .5f;

std::array<Texture2D, kVariants> gNebula{};
std::array<Texture2D, kObjectPaths.size()> gObjects{};
uint32_t gObjectSeed = 1;
Texture2D gStars{};
int gVariant = 0;
bool gLoaded = false;

Texture2D LoadPoint(const char* path) {
    if (!FileExists(path))
        return {};
    Texture2D t = LoadTexture(path);
    if (t.id == 0)
        std::cerr << "[Background] failed to load " << path << "\n";
    else
        SetTextureFilter(t, TEXTURE_FILTER_POINT);
    return t;
}

// Tile one star frame over the grid. Offsets are whole texels so stars stay on the pixel grid.
void DrawStarLayer(const Rectangle& dest, float scale, float gridWidth, int frame, float scrollX, float scrollY,
                   Color tint) {
    const Rectangle src = {static_cast<float>((frame % kStarColumns) * kStarTile),
                           static_cast<float>((frame / kStarColumns) * kStarTile), static_cast<float>(kStarTile),
                           static_cast<float>(kStarTile)};
    const float ox = -std::floor(std::fmod(scrollX - (gridWidth - kGridW) * .5f, static_cast<float>(kStarTile)));
    const float oy = -std::floor(std::fmod(scrollY, static_cast<float>(kStarTile)));
    const float startX = ox > 0 ? ox - kStarTile : ox, startY = oy > 0 ? oy - kStarTile : oy;
    for (float y = startY; y < kGridH; y += kStarTile)
        for (float x = startX; x < gridWidth; x += kStarTile)
            DrawTexturePro(gStars, src,
                           {dest.x + x * scale, dest.y + y * scale, kStarTile * scale, kStarTile * scale}, {0, 0}, 0.f,
                           tint);
}
uint32_t HashCell(int x, int y, uint32_t seed) {
    uint32_t h = seed ^ (static_cast<uint32_t>(x) * 0x9E3779B1u) ^ (static_cast<uint32_t>(y) * 0x85EBCA6Bu);
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

// Whole-texel placement so the landmarks stay on the pixel grid.
void DrawObjectLayer(const Rectangle& grid, float scale, float gridWidth, float camX, float camY) {
    const float px = camX * kTexelsPerUnit * kObjectParallax, py = camY * kTexelsPerUnit * kObjectParallax;
    const int x0 = static_cast<int>(std::floor((px - gridWidth * .5f - 160.f) / kObjectCell));
    const int x1 = static_cast<int>(std::floor((px + gridWidth * .5f + 160.f) / kObjectCell));
    const int y0 = static_cast<int>(std::floor((py - kGridH * .5f - 160.f) / kObjectCell));
    const int y1 = static_cast<int>(std::floor((py + kGridH * .5f + 160.f) / kObjectCell));
    for (int cy = y0; cy <= y1; ++cy)
        for (int cx = x0; cx <= x1; ++cx) {
            const uint32_t h = HashCell(cx, cy, gObjectSeed);
            if (h % 100 >= kObjectChancePercent)
                continue;
            const Texture2D tex = gObjects[(h >> 8) % gObjects.size()];
            if (!tex.id)
                continue;
            const float span = kObjectCell - 2.f * kObjectMargin;
            const float ox = cx * kObjectCell + kObjectMargin + static_cast<float>((h >> 12) & 0xFF) / 255.f * span;
            const float oy = cy * kObjectCell + kObjectMargin + static_cast<float>((h >> 20) & 0xFF) / 255.f * span;
            const float sx = std::floor(gridWidth * .5f + (ox - px) - tex.width * .5f);
            const float sy = std::floor(kGridH * .5f + (oy - py) - tex.height * .5f);
            if (sx > gridWidth || sy > kGridH || sx + tex.width < 0 || sy + tex.height < 0)
                continue;
            DrawTexturePro(tex, {0, 0, static_cast<float>(tex.width), static_cast<float>(tex.height)},
                           {grid.x + sx * scale, grid.y + sy * scale, tex.width * scale, tex.height * scale}, {0, 0}, 0.f,
                           WHITE);
        }
}
} // namespace

void LoadBackground() {
    for (size_t i = 0; i < gObjects.size(); ++i)
        gObjects[i] = LoadPoint(kObjectPaths[i]);
    for (int i = 0; i < kVariants; ++i)
        gNebula[i] = LoadPoint(kNebulaPaths[i]);
    gStars = LoadPoint(kStarPath);
    for (int i = 0; i < kVariants; ++i) {
        if (gNebula[i].id) {
            gLoaded = true;
        }
    }
    if (!gLoaded)
        std::cout << "[Background] no nebula art found; using flat clear colour\n";
    RollBackdropVariant();
}

void UnloadBackground() {
    for (auto& t : gNebula) {
        if (t.id)
            UnloadTexture(t);
        t = {};
    }
    if (gStars.id)
        UnloadTexture(gStars);
    gStars = {};
    for (auto& t : gObjects) {
        if (t.id)
            UnloadTexture(t);
        t = {};
    }
    gLoaded = false;
}

void RollBackdropVariant() {
    static std::mt19937 rng{std::random_device{}()};
    gVariant = std::uniform_int_distribution<int>(0, kVariants - 1)(rng);
    gObjectSeed = static_cast<uint32_t>(rng());
}

void DrawBackdrop(Rectangle dest, float camX, float camY, float timeSeconds, bool extendWidth) {
    if (!gLoaded)
        return;
    const Texture2D nebula = gNebula[gVariant].id ? gNebula[gVariant] : gNebula[0];
    if (!nebula.id)
        return;
    const float heightScale = dest.height / kGridH;
    const bool mirrorEdges = extendWidth && dest.width > kGridW * heightScale;
    const float scale = mirrorEdges ? heightScale : std::max(dest.width / kGridW, heightScale);
    const float gridWidth = mirrorEdges ? dest.width / scale : kGridW;
    const Rectangle grid = {dest.x + (dest.width - gridWidth * scale) * .5f,
                            dest.y + (dest.height - kGridH * scale) * .5f, gridWidth * scale, kGridH * scale};
    const float edgeWidth = (gridWidth - kGridW) * .5f;
    const float edgePixels = edgeWidth * scale;
    const float nebulaWidth = kGridW * scale;
    DrawTexturePro(nebula, {0.f, 0.f, kGridW, kGridH}, {grid.x + edgePixels, grid.y, nebulaWidth, grid.height},
                   {0, 0}, 0.f, WHITE);
    if (mirrorEdges) {
        DrawTexturePro(nebula, {0.f, 0.f, -edgeWidth, kGridH}, {grid.x, grid.y, edgePixels, grid.height}, {0, 0}, 0.f,
                       WHITE);
        DrawTexturePro(nebula, {kGridW - edgeWidth, 0.f, -edgeWidth, kGridH},
                       {grid.x + edgePixels + nebulaWidth, grid.y, edgePixels, grid.height}, {0, 0}, 0.f, WHITE);
    }
    if (gStars.id) {
        const int frame = static_cast<int>(std::floor(timeSeconds * kStarFps)) % kStarFrames;
        // Far layer: dimmer, offset frame and origin so the two layers never line up.
        DrawStarLayer(grid, scale, gridWidth, (frame + 2) % kStarFrames, 97.f + camX * kTexelsPerUnit * kFarParallax,
                      41.f + camY * kTexelsPerUnit * kFarParallax, {255, 255, 255, 120});
        DrawObjectLayer(grid, scale, gridWidth, camX, camY);
        DrawStarLayer(grid, scale, gridWidth, frame, camX * kTexelsPerUnit * kNearParallax,
                      camY * kTexelsPerUnit * kNearParallax, WHITE);
    }
}
