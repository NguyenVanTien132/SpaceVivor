#include "gtest/gtest.h"
#include "render/engine_trail.hpp"

#include <cmath>

namespace {

class EngineTrailTest : public ::testing::Test {
protected:
    void SetUp() override { ClearEngineTrail(); }
    void TearDown() override { ClearEngineTrail(); }
};

TrailPuff Puff(float born, float life, float x = 0.f) {
    TrailPuff puff{};
    puff.x = x;
    puff.born = born;
    puff.life = life;
    return puff;
}

int CountEmits(float interval, uint32_t seed, float step, int frames, float* firstAt = nullptr) {
    int count = 0;
    for (int i = 0; i < frames; ++i) {
        const float prev = i * step, now = (i + 1) * step;
        if (TrailEmitDue(prev, now, interval, seed)) {
            if (!count && firstAt)
                *firstAt = now;
            ++count;
        }
    }
    return count;
}

TEST_F(EngineTrailTest, EmitsOncePerIntervalWithSmallSteps) {
    // 3 s of 1 ms steps at a 0.03 s interval: 100 emits, give or take the phase at both ends.
    const int count = CountEmits(.03f, 7u, .001f, 3000);
    EXPECT_GE(count, 99);
    EXPECT_LE(count, 101);
}

TEST_F(EngineTrailTest, NeverEmitsWhenTimeStandsStill) {
    for (uint32_t seed = 0; seed < 64; ++seed) {
        EXPECT_FALSE(TrailEmitDue(1.f, 1.f, .03f, seed));
        EXPECT_FALSE(TrailEmitDue(0.f, 0.f, .03f, seed));
    }
}

TEST_F(EngineTrailTest, NeverEmitsWhenTimeRunsBackwards) {
    for (uint32_t seed = 0; seed < 64; ++seed)
        EXPECT_FALSE(TrailEmitDue(5.f, 0.f, .03f, seed));
}

TEST_F(EngineTrailTest, LongFramesEmitOncePerFrame) {
    EXPECT_EQ(CountEmits(.03f, 3u, .1f, 20), 20);
}

TEST_F(EngineTrailTest, DifferentSeedsEmitOutOfPhase) {
    float firstA = -1.f, firstB = -1.f;
    CountEmits(.1f, 1u, .001f, 200, &firstA);
    CountEmits(.1f, 2u, .001f, 200, &firstB);
    ASSERT_GT(firstA, 0.f);
    ASSERT_GT(firstB, 0.f);
    EXPECT_GT(std::abs(firstA - firstB), .002f);
}

TEST_F(EngineTrailTest, AddedPuffsAreStoredInOrder) {
    AddTrailPuff(Puff(0.f, 1.f, 1.f));
    AddTrailPuff(Puff(0.f, 1.f, 2.f));
    ASSERT_EQ(TrailPuffSlots(), 2);
    EXPECT_FLOAT_EQ(TrailPuffBegin()[0].x, 1.f);
    EXPECT_FLOAT_EQ(TrailPuffBegin()[1].x, 2.f);
}

TEST_F(EngineTrailTest, FullStoreOverwritesTheOldestPuff) {
    for (int i = 0; i < kTrailPuffCapacity; ++i)
        AddTrailPuff(Puff(0.f, 1.f, static_cast<float>(i)));
    EXPECT_EQ(TrailPuffSlots(), kTrailPuffCapacity);

    AddTrailPuff(Puff(0.f, 1.f, -1.f));
    AddTrailPuff(Puff(0.f, 1.f, -2.f));
    EXPECT_EQ(TrailPuffSlots(), kTrailPuffCapacity);
    EXPECT_FLOAT_EQ(TrailPuffBegin()[0].x, -1.f);
    EXPECT_FLOAT_EQ(TrailPuffBegin()[1].x, -2.f);
    EXPECT_FLOAT_EQ(TrailPuffBegin()[2].x, 2.f);
}

TEST_F(EngineTrailTest, ClearEmptiesTheStore) {
    AddTrailPuff(Puff(0.f, 1.f));
    AddTrailPuff(Puff(0.f, 1.f));
    ClearEngineTrail();
    EXPECT_EQ(TrailPuffSlots(), 0);
    EXPECT_EQ(CountLiveTrailPuffs(0.f), 0);

    AddTrailPuff(Puff(0.f, 1.f, 9.f));
    ASSERT_EQ(TrailPuffSlots(), 1);
    EXPECT_FLOAT_EQ(TrailPuffBegin()[0].x, 9.f);
}

TEST_F(EngineTrailTest, LiveCountLeavesOutExpiredPuffs) {
    AddTrailPuff(Puff(0.f, .5f));
    AddTrailPuff(Puff(0.f, 1.f));
    AddTrailPuff(Puff(.8f, .5f));
    EXPECT_EQ(CountLiveTrailPuffs(.1f), 2);
    EXPECT_EQ(CountLiveTrailPuffs(.9f), 2);
    EXPECT_EQ(CountLiveTrailPuffs(1.2f), 1);
    EXPECT_EQ(CountLiveTrailPuffs(2.f), 0);
}

} // namespace
