// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pose_history.h"

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

constexpr float kHalfTurn = 3.14159265F;

TEST(PoseDriveHistory, AnEmptyHistoryHasNothingToSay) {
    PoseHistory history;
    HistoryPoint point;
    EXPECT_FALSE(history.Sample(0.0F, point));
    EXPECT_EQ(history.Reach(), 0.0F);
}

TEST(PoseDriveHistory, WhereTheCharacterWasIsReadInTheFrameItHasNow) {
    PoseHistory history(2.0F);
    for (int i = 0; i <= 10; ++i) {
        history.Record(static_cast<float>(i) * 0.1F, PlanarVector{0.0F, static_cast<float>(i) * 0.2F}, 0.0F);
    }
    HistoryPoint point;
    ASSERT_TRUE(history.Sample(0.5F, point));
    EXPECT_NEAR(point.position.x, 0.0F, 1.0e-5F);
    EXPECT_NEAR(point.position.z, -1.0F, 1.0e-4F);
    EXPECT_NEAR(point.facing.z, 1.0F, 1.0e-5F);
    EXPECT_NEAR(point.velocity.z, 2.0F, 1.0e-3F);
    ASSERT_TRUE(history.Sample(0.0F, point));
    EXPECT_NEAR(point.position.z, 0.0F, 1.0e-5F);
}

TEST(PoseDriveHistory, ATimeBetweenTwoSamplesIsInterpolated) {
    PoseHistory history;
    history.Record(0.0F, PlanarVector{0.0F, 0.0F}, 0.0F);
    history.Record(1.0F, PlanarVector{0.0F, 4.0F}, 0.0F);
    HistoryPoint point;
    ASSERT_TRUE(history.Sample(0.25F, point));
    EXPECT_NEAR(point.position.z, -1.0F, 1.0e-5F);
}

TEST(PoseDriveHistory, AskingFurtherBackThanTheRecordReachesIsRefused) {
    PoseHistory history;
    history.Record(0.0F, PlanarVector{}, 0.0F);
    history.Record(0.5F, PlanarVector{}, 0.0F);
    HistoryPoint point;
    EXPECT_TRUE(history.Sample(0.5F, point));
    EXPECT_FALSE(history.Sample(0.6F, point));
    EXPECT_FALSE(history.Sample(-0.1F, point));
    EXPECT_FALSE(history.Sample(std::numeric_limits<float>::quiet_NaN(), point));
}

TEST(PoseDriveHistory, OnlyTheWindowIsKept) {
    PoseHistory history(1.0F);
    for (int i = 0; i <= 50; ++i) {
        history.Record(static_cast<float>(i) * 0.1F, PlanarVector{}, 0.0F);
    }
    EXPECT_LE(history.Reach(), 1.2F);
    EXPECT_GE(history.Reach(), 1.0F);
    EXPECT_LE(history.Size(), 13U);
    HistoryPoint point;
    EXPECT_TRUE(history.Sample(1.0F, point));
    EXPECT_FALSE(history.Sample(1.5F, point));
}

TEST(PoseDriveHistory, ATimeThatDoesNotMoveForwardStartsTheRecordOver) {
    PoseHistory history;
    history.Record(5.0F, PlanarVector{1.0F, 1.0F}, 0.0F);
    history.Record(6.0F, PlanarVector{2.0F, 2.0F}, 0.0F);
    history.Record(1.0F, PlanarVector{100.0F, 100.0F}, 0.0F);
    EXPECT_EQ(history.Size(), 1U);
    HistoryPoint point;
    EXPECT_FALSE(history.Sample(0.5F, point));
}

TEST(PoseDriveHistory, ValuesThatAreNotNumbersAreNotKept) {
    PoseHistory history;
    history.Record(0.0F, PlanarVector{}, 0.0F);
    history.Record(0.1F, PlanarVector{std::numeric_limits<float>::infinity(), 0.0F}, 0.0F);
    EXPECT_EQ(history.Size(), 0U);
}

TEST(PoseDriveHistory, ATurnIsReadAsTheFacingItHadAndTheShortestWayRound) {
    PoseHistory history;
    // The heading crosses the half-turn seam: from just below pi to just beyond -pi is a small turn, not a full one.
    history.Record(0.0F, PlanarVector{}, kHalfTurn - 0.1F);
    history.Record(1.0F, PlanarVector{}, -kHalfTurn + 0.1F);
    HistoryPoint point;
    ASSERT_TRUE(history.Sample(0.5F, point));
    // Facing then, in the frame now: the character has turned 0.1 rad one way, so it faced 0.1 rad the other way.
    EXPECT_NEAR(std::atan2(point.facing.x, point.facing.z), -0.1F, 1.0e-3F);
}

TEST(PoseDriveHistory, TheWindowIsClampedToWhatIsAllowed) {
    EXPECT_EQ(PoseHistory(100.0F).WindowSeconds(), kMaximumHistorySeconds);
    EXPECT_EQ(PoseHistory(-1.0F).WindowSeconds(), kDefaultHistorySeconds);
    EXPECT_EQ(PoseHistory(std::numeric_limits<float>::quiet_NaN()).WindowSeconds(), kDefaultHistorySeconds);
}

TEST(PoseDriveHistory, TheMemoryIsBoundedWhateverTheFrameRate) {
    PoseHistory history(10.0F);
    for (int i = 0; i < 20000; ++i) {
        history.Record(static_cast<float>(i) * 0.0005F, PlanarVector{}, 0.0F);
    }
    EXPECT_LE(history.Size(), kMaximumHistorySamples);
}

} // namespace
} // namespace AE::PoseDrive
