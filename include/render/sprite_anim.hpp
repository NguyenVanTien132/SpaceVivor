#pragma once

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <string>
#include <vector>

// Sprite-sheet animation data parsed from the art manifest. Pure logic (no GL)
// so frame selection and validation are unit-testable.
//
// Manifest record (both keys optional; no "anim" = static sprite):
//   "anim":  {"frames": 5, "fps": 8, "loop": true, "columns": 5, "frame_size": [24, 24]}
//   "clips": {"warn": {"from": 3, "to": 4, "fps": 12, "loop": false}}
struct AnimClip {
    std::string name;
    int from = 0, to = 0; // inclusive frame range
    float fps = 0.f;
    bool loop = true;
};

struct SpriteAnim {
    int frames = 1, columns = 1;
    int frameWidth = 0, frameHeight = 0;
    float fps = 0.f;
    bool loop = true;
    std::vector<AnimClip> clips;

    // Index of a named clip, or -1 (whole sheet).
    int findClip(const std::string& name) const;
};

struct AnimFrameRect {
    float x = 0, y = 0, w = 0, h = 0;
};

// Throws std::runtime_error with a message naming `id` when the record is invalid
// for an image of imageWidth x imageHeight. Returns false when the record has no "anim".
bool ParseSpriteAnim(const nlohmann::json& record, int imageWidth, int imageHeight, const std::string& id,
                     SpriteAnim& out);

// Frame to show at `timeSeconds`. `phase` (a stable per-entity hash) shifts the start so
// entities of one type do not blink in unison. `clip` < 0 plays the whole sheet.
// `clipStart` is the time the clip began, used by non-looping clips (they hold their last frame).
int ResolveAnimFrame(const SpriteAnim& anim, float timeSeconds, uint32_t phase, int clip = -1, float clipStart = 0.f);

AnimFrameRect AnimFrameSource(const SpriteAnim& anim, int frame);
