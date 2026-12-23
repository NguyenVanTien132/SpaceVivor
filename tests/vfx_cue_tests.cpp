#include "gtest/gtest.h"
#include "systems/vfx_cue.hpp"

namespace {

class VfxCueTest : public ::testing::Test {
protected:
    void SetUp() override { ClearVfxCues(); }
    void TearDown() override { ClearVfxCues(); }
};

void Settle() {
    TickVfxCues(0.f);
}

TEST_F(VfxCueTest, SpawnSetsLookDurationAndPayload) {
    ASSERT_TRUE(SpawnShatterCue(1.f, 2.f, VfxCueLook::ShatterRust));
    ASSERT_TRUE(SpawnBossBlastCue(3.f, 4.f, 30.f));
    ASSERT_TRUE(SpawnAbsorbCue(5.f, 6.f, VfxCueLook::AbsorbGold));
    ASSERT_TRUE(SpawnWeaponVanishCue(7.f, 8.f, 3, 28.f));
    ASSERT_EQ(VfxCueSize(), 4);

    const VfxCue* cues = VfxCueBegin();
    EXPECT_EQ(cues[0].look, VfxCueLook::ShatterRust);
    EXPECT_FLOAT_EQ(cues[0].x, 1.f);
    EXPECT_FLOAT_EQ(cues[0].y, 2.f);
    EXPECT_FLOAT_EQ(cues[0].duration, .6f);
    EXPECT_EQ(cues[1].look, VfxCueLook::BossBlast);
    EXPECT_FLOAT_EQ(cues[1].duration, .92f);
    EXPECT_FLOAT_EQ(cues[1].size, 30.f * 1.65f);
    EXPECT_EQ(cues[2].look, VfxCueLook::AbsorbGold);
    EXPECT_FLOAT_EQ(cues[2].duration, .22f);
    EXPECT_EQ(cues[3].look, VfxCueLook::WeaponVanish);
    EXPECT_FLOAT_EQ(cues[3].duration, .3f);
    EXPECT_FLOAT_EQ(cues[3].size, 28.f);
    EXPECT_EQ(cues[3].weaponDefId, 3);
    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(cues[i].fresh);
        EXPECT_FLOAT_EQ(cues[i].remaining, cues[i].duration);
    }
}

TEST_F(VfxCueTest, BossBlastClampsItsSpread) {
    SpawnBossBlastCue(0.f, 0.f, 5.f);
    SpawnBossBlastCue(0.f, 0.f, 100.f);
    EXPECT_FLOAT_EQ(VfxCueBegin()[0].size, 18.f);
    EXPECT_FLOAT_EQ(VfxCueBegin()[1].size, 96.f);
}

TEST_F(VfxCueTest, FirstTickOnlyClearsFresh) {
    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbTeal);
    TickVfxCues(.1f);
    ASSERT_EQ(VfxCueSize(), 1);
    EXPECT_FALSE(VfxCueBegin()[0].fresh);
    EXPECT_FLOAT_EQ(VfxCueBegin()[0].remaining, .22f);

    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbTeal);
    TickVfxCues(0.f);
    ASSERT_EQ(VfxCueSize(), 2);
    EXPECT_FALSE(VfxCueBegin()[1].fresh);
    EXPECT_FLOAT_EQ(VfxCueBegin()[1].remaining, .22f);
}

TEST_F(VfxCueTest, ExpiresOnceItsDurationHasPassed) {
    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbHeal);
    Settle();
    TickVfxCues(.1f);
    TickVfxCues(.1f);
    ASSERT_EQ(VfxCueSize(), 1);
    EXPECT_NEAR(VfxCueBegin()[0].remaining, .02f, 1e-5f);
    TickVfxCues(.1f);
    EXPECT_EQ(VfxCueSize(), 0);
}

TEST_F(VfxCueTest, CountersSkipFreshCuesAndKeepCuesAboutToExpire) {
    SpawnShatterCue(0.f, 0.f, VfxCueLook::ShatterSteel);
    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbTeal);
    EXPECT_EQ(CountDeathCues(), 0);
    EXPECT_EQ(CountAbsorbCues(), 0);

    Settle();
    TickVfxCues(.21f);
    EXPECT_EQ(CountDeathCues(), 1);
    EXPECT_EQ(CountAbsorbCues(), 1);

    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbGold);
    EXPECT_EQ(CountAbsorbCues(), 1);

    TickVfxCues(.05f);
    EXPECT_EQ(CountAbsorbCues(), 1);
    EXPECT_EQ(VfxCueBegin()[1].look, VfxCueLook::AbsorbGold);
}

TEST_F(VfxCueTest, DeathCountIncludesBossAndLeavesOutTheOtherLooks) {
    SpawnShatterCue(0.f, 0.f, VfxCueLook::ShatterSteel);
    SpawnShatterCue(0.f, 0.f, VfxCueLook::ShatterViolet);
    SpawnBossBlastCue(0.f, 0.f, 40.f);
    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbTeal);
    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbHeal);
    SpawnWeaponVanishCue(0.f, 0.f, 1, 24.f);
    Settle();
    EXPECT_EQ(CountDeathCues(), 3);
    EXPECT_EQ(CountAbsorbCues(), 2);
}

TEST_F(VfxCueTest, RemovingACueKeepsTheOrderOfTheRest) {
    SpawnAbsorbCue(1.f, 0.f, VfxCueLook::AbsorbTeal);
    SpawnShatterCue(2.f, 0.f, VfxCueLook::ShatterSteel);
    SpawnWeaponVanishCue(3.f, 0.f, 1, 24.f);
    SpawnShatterCue(4.f, 0.f, VfxCueLook::ShatterRust);
    Settle();

    TickVfxCues(.25f);
    ASSERT_EQ(VfxCueSize(), 3);
    EXPECT_FLOAT_EQ(VfxCueBegin()[0].x, 2.f);
    EXPECT_FLOAT_EQ(VfxCueBegin()[1].x, 3.f);
    EXPECT_FLOAT_EQ(VfxCueBegin()[2].x, 4.f);

    TickVfxCues(.1f);
    ASSERT_EQ(VfxCueSize(), 2);
    EXPECT_FLOAT_EQ(VfxCueBegin()[0].x, 2.f);
    EXPECT_FLOAT_EQ(VfxCueBegin()[1].x, 4.f);
}

TEST_F(VfxCueTest, FullStoreRejectsSpawn) {
    for (int i = 0; i < kVfxCueCapacity; ++i)
        ASSERT_TRUE(SpawnShatterCue(0.f, 0.f, VfxCueLook::ShatterSteel));
    EXPECT_FALSE(SpawnShatterCue(0.f, 0.f, VfxCueLook::ShatterSteel));
    EXPECT_FALSE(SpawnWeaponVanishCue(0.f, 0.f, 1, 24.f));
    EXPECT_EQ(VfxCueSize(), kVfxCueCapacity);
}

TEST_F(VfxCueTest, ClearEmptiesTheStore) {
    SpawnShatterCue(0.f, 0.f, VfxCueLook::ShatterSteel);
    SpawnAbsorbCue(0.f, 0.f, VfxCueLook::AbsorbTeal);
    Settle();
    ClearVfxCues();
    EXPECT_EQ(VfxCueSize(), 0);
    EXPECT_EQ(CountDeathCues(), 0);
    EXPECT_EQ(CountAbsorbCues(), 0);
}

} // namespace
