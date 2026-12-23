#include "render/sprite_anim.hpp"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include <stdexcept>

int SpriteAnim::findClip(const std::string& name) const {
    for (size_t i = 0; i < clips.size(); ++i)
        if (clips[i].name == name)
            return static_cast<int>(i);
    return -1;
}

bool ParseSpriteAnim(const nlohmann::json& record, int imageWidth, int imageHeight, const std::string& id,
                     SpriteAnim& out) {
    if (!record.contains("anim"))
        return false;
    const auto fail = [&](const std::string& why) { throw std::runtime_error("sprite anim '" + id + "': " + why); };
    const auto& a = record.at("anim");
    if (!a.is_object())
        fail("anim must be an object");
    SpriteAnim anim;
    const auto positiveInt = [&](const char* key) {
        if (!a.contains(key) || !a.at(key).is_number_integer() || a.at(key).get<int>() <= 0)
            fail(std::string(key) + " must be a positive integer");
        return a.at(key).get<int>();
    };
    anim.frames = positiveInt("frames");
    anim.columns = positiveInt("columns");
    if (!a.contains("frame_size") || !a.at("frame_size").is_array() || a.at("frame_size").size() != 2 ||
        !a.at("frame_size")[0].is_number_integer() || !a.at("frame_size")[1].is_number_integer())
        fail("frame_size must be [width, height]");
    anim.frameWidth = a.at("frame_size")[0].get<int>();
    anim.frameHeight = a.at("frame_size")[1].get<int>();
    if (anim.frameWidth <= 0 || anim.frameHeight <= 0)
        fail("frame_size must be positive");
    if (!a.contains("fps") || !a.at("fps").is_number() || a.at("fps").get<float>() < 0.f)
        fail("fps must be a number >= 0");
    anim.fps = a.at("fps").get<float>();
    anim.loop = a.value("loop", true);
    if (anim.columns > anim.frames)
        fail("columns exceeds frames");
    const int rows = (anim.frames + anim.columns - 1) / anim.columns;
    if (anim.columns * anim.frameWidth > imageWidth || rows * anim.frameHeight > imageHeight)
        fail("frames x columns x frame_size do not fit the image (" + std::to_string(imageWidth) + "x" +
             std::to_string(imageHeight) + ")");

    if (record.contains("clips")) {
        const auto& clips = record.at("clips");
        if (!clips.is_object())
            fail("clips must be an object");
        for (const auto& [name, c] : clips.items()) {
            if (!c.is_object() || !c.contains("from") || !c.contains("to") || !c.at("from").is_number_integer() ||
                !c.at("to").is_number_integer())
                fail("clip '" + name + "' needs integer from/to");
            AnimClip clip;
            clip.name = name;
            clip.from = c.at("from").get<int>();
            clip.to = c.at("to").get<int>();
            if (clip.from < 0 || clip.to < clip.from || clip.to >= anim.frames)
                fail("clip '" + name + "' range is outside the sheet");
            clip.fps = c.value("fps", anim.fps);
            if (clip.fps < 0.f)
                fail("clip '" + name + "' fps must be >= 0");
            clip.loop = c.value("loop", true);
            anim.clips.push_back(std::move(clip));
        }
    }
    out = std::move(anim);
    return true;
}

int ResolveAnimFrame(const SpriteAnim& anim, float timeSeconds, uint32_t phase, int clip, float clipStart) {
    int first = 0, last = anim.frames - 1;
    float fps = anim.fps;
    bool loop = anim.loop;
    if (clip >= 0 && clip < static_cast<int>(anim.clips.size())) {
        const AnimClip& c = anim.clips[static_cast<size_t>(clip)];
        first = c.from;
        last = c.to;
        fps = c.fps;
        loop = c.loop;
    }
    const int count = last - first + 1;
    if (count <= 1 || fps <= 0.f)
        return first;
    if (!loop) {
        const int step = static_cast<int>(std::max(0.f, timeSeconds - clipStart) * fps);
        return first + std::min(step, count - 1);
    }
    // Phase offsets the starting frame; the whole-cycle hash keeps neighbours out of step.
    const int step = static_cast<int>(std::floor(timeSeconds * fps)) + static_cast<int>(phase % count);
    return first + step % count;
}

AnimFrameRect AnimFrameSource(const SpriteAnim& anim, int frame) {
    frame = std::clamp(frame, 0, anim.frames - 1);
    return {static_cast<float>((frame % anim.columns) * anim.frameWidth),
            static_cast<float>((frame / anim.columns) * anim.frameHeight), static_cast<float>(anim.frameWidth),
            static_cast<float>(anim.frameHeight)};
}
