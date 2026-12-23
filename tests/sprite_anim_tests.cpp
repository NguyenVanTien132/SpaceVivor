#include "render/sprite_anim.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <set>
#include <stdexcept>

namespace {
using nlohmann::json;

json Record(json anim, json clips = nullptr) {
    json r{{"id", "t"}, {"anim", std::move(anim)}};
    if (!clips.is_null())
        r["clips"] = std::move(clips);
    return r;
}

json Sheet5() {
    return {{"frames", 5}, {"fps", 10}, {"loop", true}, {"columns", 5}, {"frame_size", {24, 24}}};
}

SpriteAnim Parse(const json& r, int w = 120, int h = 24) {
    SpriteAnim a;
    EXPECT_TRUE(ParseSpriteAnim(r, w, h, "t", a));
    return a;
}
} // namespace

TEST(SpriteAnim, StaticRecordHasNoAnim) {
    SpriteAnim a;
    EXPECT_FALSE(ParseSpriteAnim(json{{"id", "t"}}, 24, 24, "t", a));
}

TEST(SpriteAnim, FrameSourceWalksColumnsThenRows) {
    const SpriteAnim a = Parse(Record({{"frames", 5}, {"fps", 8}, {"columns", 2}, {"frame_size", {16, 8}}}), 32, 24);
    const AnimFrameRect f = AnimFrameSource(a, 3);
    EXPECT_EQ(f.x, 16.f);
    EXPECT_EQ(f.y, 8.f);
    EXPECT_EQ(f.w, 16.f);
    EXPECT_EQ(f.h, 8.f);
}

TEST(SpriteAnim, LoopsOverTime) {
    const SpriteAnim a = Parse(Record(Sheet5()));
    EXPECT_EQ(ResolveAnimFrame(a, 0.f, 0), 0);
    EXPECT_EQ(ResolveAnimFrame(a, 0.25f, 0), 2);
    EXPECT_EQ(ResolveAnimFrame(a, 0.5f, 0), 0); // 5 frames at 10 fps = 0.5 s cycle
}

TEST(SpriteAnim, PhaseDesynchronisesEntities) {
    const SpriteAnim a = Parse(Record(Sheet5()));
    std::set<int> frames;
    for (uint32_t phase = 0; phase < 5; ++phase)
        frames.insert(ResolveAnimFrame(a, 1.f, phase));
    EXPECT_EQ(frames.size(), 5u);
}

TEST(SpriteAnim, NonLoopingClipHoldsLastFrame) {
    const SpriteAnim a = Parse(Record(Sheet5(), {{"warn", {{"from", 3}, {"to", 4}, {"fps", 10}, {"loop", false}}}}));
    const int clip = a.findClip("warn");
    ASSERT_GE(clip, 0);
    EXPECT_EQ(ResolveAnimFrame(a, 5.0f, 7, clip, 5.0f), 3);
    EXPECT_EQ(ResolveAnimFrame(a, 5.15f, 7, clip, 5.0f), 4);
    EXPECT_EQ(ResolveAnimFrame(a, 99.f, 7, clip, 5.0f), 4);
    EXPECT_EQ(a.findClip("missing"), -1);
}

TEST(SpriteAnim, ZeroFpsShowsFirstFrame) {
    json anim = Sheet5();
    anim["fps"] = 0;
    EXPECT_EQ(ResolveAnimFrame(Parse(Record(anim)), 3.f, 2), 0);
}

TEST(SpriteAnim, RejectsInvalidManifests) {
    SpriteAnim a;
    const auto bad = [&](json r, int w = 120, int h = 24) {
        EXPECT_THROW(ParseSpriteAnim(r, w, h, "t", a), std::runtime_error);
    };
    bad(Record(Sheet5()), 100, 24); // image too narrow
    bad(Record(Sheet5()), 120, 10); // image too short
    json noFrames = Sheet5();
    noFrames["frames"] = 0;
    bad(Record(noFrames));
    json wideColumns = Sheet5();
    wideColumns["columns"] = 6;
    bad(Record(wideColumns));
    json badSize = Sheet5();
    badSize["frame_size"] = {24};
    bad(Record(badSize));
    json negFps = Sheet5();
    negFps["fps"] = -1;
    bad(Record(negFps));
    bad(Record(Sheet5(), {{"c", {{"from", 2}, {"to", 9}}}}));
    bad(Record(Sheet5(), {{"c", {{"from", 3}, {"to", 1}}}}));
}
