// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pair_math.h"

#include <cmath>
#include <numbers>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;

void ExpectPose(const PlanarPose& a, const PlanarPose& b, const float tolerance = 1.0e-4F) {
    EXPECT_NEAR(a.position.x, b.position.x, tolerance);
    EXPECT_NEAR(a.position.y, b.position.y, tolerance);
    EXPECT_NEAR(a.position.z, b.position.z, tolerance);
    EXPECT_NEAR(std::fabs(WrapAngle(a.yaw - b.yaw)), 0.0F, tolerance);
}

TEST(PairMathTest, AnglesAreWrappedIntoHalfOpenRange) {
    EXPECT_NEAR(WrapAngle(3.0F * kPi), kPi, 1.0e-4F);
    EXPECT_NEAR(WrapAngle(-kPi), kPi, 1.0e-4F);
    EXPECT_NEAR(WrapAngle(2.5F * kPi), 0.5F * kPi, 1.0e-4F);
    EXPECT_EQ(WrapAngle(std::nanf("")), 0.0F);
}

TEST(PairMathTest, AYawOfZeroFacesPlusZAndPositiveTurnsTowardPlusX) {
    const PlanarPose facingX{{0.0F, 0.0F, 0.0F}, 0.5F * kPi};
    const Math::Vector3 ahead = TransformPoint(facingX, Math::Vector3{0.0F, 0.0F, 1.0F});
    EXPECT_NEAR(ahead.x, 1.0F, 1.0e-5F);
    EXPECT_NEAR(ahead.z, 0.0F, 1.0e-5F);
    const Math::Vector3 right = TransformPoint(facingX, Math::Vector3{1.0F, 0.0F, 0.0F});
    EXPECT_NEAR(right.z, -1.0F, 1.0e-5F);
}

TEST(PairMathTest, ComposeAndInverseUndoEachOther) {
    const PlanarPose pose{{2.0F, 0.5F, -3.0F}, 1.1F};
    ExpectPose(Compose(pose, Inverse(pose)), PlanarPose{});
    ExpectPose(Compose(Inverse(pose), pose), PlanarPose{});
}

TEST(PairMathTest, RelativeGivesTheTargetBackWhenComposed) {
    const PlanarPose from{{1.0F, 0.0F, 2.0F}, -0.7F};
    const PlanarPose target{{-2.0F, 1.0F, 5.0F}, 2.3F};
    ExpectPose(Compose(from, Relative(from, target)), target);
    const PlanarPose seen = Relative(from, PlanarPose{TransformPoint(from, Math::Vector3{0.0F, 0.0F, 2.0F}), from.yaw});
    EXPECT_NEAR(seen.position.z, 2.0F, 1.0e-4F) << "a point two metres ahead of someone is two metres ahead of them";
    EXPECT_NEAR(seen.position.x, 0.0F, 1.0e-4F);
}

TEST(PairMathTest, PlacingAClipByItsAnchorLandsTheAnchorOnTheWorldAnchor) {
    const PlanarPose worldAnchor{{4.0F, 0.0F, 1.0F}, 0.8F};
    const PlanarPose clipAnchor{{0.3F, 0.0F, 1.2F}, -0.4F};   // authored: the anchor is 1.2 m ahead of the clip's root
    const PlanarPose root = PlaceByAnchor(worldAnchor, clipAnchor);
    ExpectPose(Compose(root, clipAnchor), worldAnchor);
}

TEST(PairMathTest, TheGapIsMeasuredOnTheGroundInHeightAndInTurn) {
    const PlanarPose a{{0.0F, 0.0F, 0.0F}, 0.1F};
    const PlanarPose b{{3.0F, 0.4F, 4.0F}, -0.1F + 2.0F * kPi};
    const PoseGap gap = Gap(a, b);
    EXPECT_NEAR(gap.ground, 5.0F, 1.0e-5F);
    EXPECT_NEAR(gap.height, 0.4F, 1.0e-5F);
    EXPECT_NEAR(gap.turn, 0.2F, 1.0e-4F) << "a full turn is no turn";
    EXPECT_TRUE(WithinGap(gap, 5.0F, 0.5F, 0.3F));
    EXPECT_FALSE(WithinGap(gap, 4.9F, 0.5F, 0.3F));
    EXPECT_FALSE(WithinGap(gap, 5.0F, 0.3F, 0.3F));
    EXPECT_FALSE(WithinGap(gap, 5.0F, 0.5F, 0.1F));
}

TEST(PairMathTest, ContactsThatAreARigidMoveApartAreFoundExactly) {
    const PlanarPose truth{{1.5F, 0.25F, -2.0F}, 0.9F};
    const std::vector<Math::Vector3> sources{{0.0F, 1.0F, 0.0F}, {0.5F, 1.2F, 0.1F}, {-0.3F, 0.9F, 0.7F}};
    std::vector<ContactPair> pairs;
    for (const Math::Vector3& source : sources) {
        pairs.push_back(ContactPair{source, TransformPoint(truth, source), 1.0F});
    }
    const ContactFit fit = FitContacts(pairs);
    ASSERT_TRUE(fit.ok);
    EXPECT_TRUE(fit.turnKnown);
    EXPECT_NEAR(fit.residual, 0.0F, 1.0e-4F);
    ExpectPose(fit.pose, truth, 1.0e-3F);
}

TEST(PairMathTest, ContactsThatDoNotQuiteMeetLeaveAResidualAndAHeavierOneWins) {
    std::vector<ContactPair> pairs{{{0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, 1.0F}, {{1.0F, 0.0F, 0.0F}, {1.2F, 0.0F, 0.0F}, 1.0F}};
    const ContactFit even = FitContacts(pairs);
    ASSERT_TRUE(even.ok);
    EXPECT_GT(even.residual, 0.0F);
    pairs[1].weight = 50.0F;
    const ContactFit heavy = FitContacts(pairs);
    ASSERT_TRUE(heavy.ok);
    const Math::Vector3 second = TransformPoint(heavy.pose, pairs[1].source);
    EXPECT_NEAR(second.x, 1.2F, 0.02F) << "the heavy pair is met almost exactly";
}

TEST(PairMathTest, OneContactMovesButCannotTurnAndNothingUsableFails) {
    const std::vector<ContactPair> one{{{0.0F, 0.0F, 0.0F}, {2.0F, 1.0F, 3.0F}, 1.0F}};
    const ContactFit fit = FitContacts(one);
    ASSERT_TRUE(fit.ok);
    EXPECT_FALSE(fit.turnKnown);
    EXPECT_EQ(fit.pose.yaw, 0.0F);
    EXPECT_NEAR(fit.pose.position.x, 2.0F, 1.0e-5F);
    EXPECT_NEAR(fit.pose.position.y, 1.0F, 1.0e-5F);
    EXPECT_NEAR(fit.residual, 0.0F, 1.0e-5F);
    EXPECT_FALSE(FitContacts({}).ok);
    const std::vector<ContactPair> weightless{{{}, {1.0F, 0.0F, 0.0F}, 0.0F}};
    EXPECT_FALSE(FitContacts(weightless).ok);
    const std::vector<ContactPair> broken{{{}, {std::nanf(""), 0.0F, 0.0F}, 1.0F}};
    EXPECT_FALSE(FitContacts(broken).ok);
}

TEST(PairMathTest, TheCorrectionRampsSmoothlyBetweenItsLimits) {
    EXPECT_EQ(CorrectionWeight(0.0F, 0.2F, 0.6F), 0.0F);
    EXPECT_EQ(CorrectionWeight(0.2F, 0.2F, 0.6F), 0.0F);
    EXPECT_NEAR(CorrectionWeight(0.4F, 0.2F, 0.6F), 0.5F, 1.0e-5F);
    EXPECT_EQ(CorrectionWeight(0.6F, 0.2F, 0.6F), 1.0F);
    EXPECT_EQ(CorrectionWeight(1.0F, 0.2F, 0.6F), 1.0F);
    float last = 0.0F;
    for (int i = 0; i <= 20; ++i) {
        const float w = CorrectionWeight(static_cast<float>(i) / 20.0F, 0.2F, 0.6F);
        EXPECT_GE(w, last);
        last = w;
    }
    EXPECT_EQ(CorrectionWeight(0.5F, 0.6F, 0.6F), 0.0F) << "an instant correction waits for its moment";
    EXPECT_EQ(CorrectionWeight(0.6F, 0.6F, 0.6F), 1.0F);
    EXPECT_EQ(CorrectionWeight(std::nanf(""), 0.2F, 0.6F), 0.0F);
}

TEST(PairMathTest, ACorrectionTakesAPoseToItsTargetAndTheShortestWayRound) {
    const PlanarPose from{{0.0F, 0.0F, 0.0F}, 3.0F};
    const PlanarPose to{{1.0F, 0.5F, 2.0F}, -3.0F};
    const PlanarPose correction = CorrectionBetween(from, to);
    EXPECT_NEAR(correction.yaw, 2.0F * kPi - 6.0F, 1.0e-4F) << "the short way across the back, not 6 radians round";
    ExpectPose(ApplyCorrection(from, correction, 1.0F), to);
    ExpectPose(ApplyCorrection(from, correction, 0.0F), from);
    const PlanarPose half = ApplyCorrection(from, correction, 0.5F);
    EXPECT_NEAR(half.position.z, 1.0F, 1.0e-5F);
    EXPECT_EQ(ApplyCorrection(from, correction, std::nanf("")).position, from.position);
}

} // namespace
} // namespace AE::PoseDrive
