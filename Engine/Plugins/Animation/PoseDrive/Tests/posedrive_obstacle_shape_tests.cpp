// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_obstacle_shape.h"

#include "posedrive_fake_world.h"

#include <cmath>
#include <numbers>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Math::Vector3;

constexpr float kQuarterTurn = std::numbers::pi_v<float> * 0.5F;

class ObstacleShapeTest : public ::testing::Test {
protected:
    void SetUp() override {
        world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 50.0F});   // the ground, top at y = 0
    }
    [[nodiscard]] ProbeRayFn Cast() const {
        return [this](const Vector3& origin, const Vector3& direction, const float range, ProbeHit& hit) {
            return world.Cast(origin, direction, range, hit);
        };
    }
    [[nodiscard]] ObstacleShape Measure(const float heading = 0.0F) const {
        return MeasureObstacle(Vector3{0.0F, 0.0F, 0.0F}, heading, settings, Cast());
    }
    [[nodiscard]] GapShape MeasureTheGap(const float heading = 0.0F) const {
        return MeasureGap(Vector3{0.0F, 0.0F, 0.0F}, heading, settings, Cast());
    }
    Testing::FakeWorld world;
    ShapeSettings settings;
};

TEST_F(ObstacleShapeTest, FlatGroundHasNoObstacleAndNoGap) {
    const SurroundingShape shape = MeasureShape(Vector3{}, 0.0F, settings, Cast());
    EXPECT_FALSE(shape.obstacle.present);
    EXPECT_FLOAT_EQ(shape.obstacle.distance, settings.faceRange);
    EXPECT_FALSE(shape.gap.present);
    EXPECT_FLOAT_EQ(shape.gap.distance, settings.gapRange);
}

TEST_F(ObstacleShapeTest, ABoxIsMeasuredOnAllSides) {
    world.Add({-1.05F, 0.0F, 1.0F}, {1.05F, 1.0F, 1.6F});   // 1 m high, 0.6 m deep, 2.1 m wide, a metre ahead
    const ObstacleShape shape = Measure();
    ASSERT_TRUE(shape.present);
    EXPECT_NEAR(shape.distance, 1.0F, 0.01F);
    EXPECT_NEAR(shape.height, 1.0F, 0.01F);
    EXPECT_NEAR(shape.depth, 0.6F, 0.11F);
    EXPECT_FALSE(shape.depthUnbounded);
    EXPECT_NEAR(shape.width, 2.0F, 0.11F);
    EXPECT_NEAR(shape.leftExtent, shape.rightExtent, 0.11F);
    EXPECT_FALSE(shape.widthBeyondScan);
    EXPECT_FALSE(shape.tallerThanScan);
    EXPECT_TRUE(shape.hasLanding);
    EXPECT_NEAR(shape.landingHeight, 0.0F, 0.01F);
    EXPECT_NEAR(shape.landingSpace, settings.landingRange, 0.11F) << "level ground goes on behind it";
    EXPECT_NEAR(shape.clearanceAbove, settings.clearanceRange, 0.01F);
}

TEST_F(ObstacleShapeTest, AnyHeightIsMeasuredWithoutPresets) {
    for (const float top : {0.2F, 0.5F, 0.75F, 1.3F, 2.2F}) {
        world.Clear();
        world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 50.0F});
        world.Add({-1.0F, 0.0F, 1.5F}, {1.0F, top, 2.0F});
        const ObstacleShape shape = Measure();
        ASSERT_TRUE(shape.present) << top;
        EXPECT_NEAR(shape.height, top, 0.01F) << top;
        EXPECT_NEAR(shape.distance, 1.5F, 0.01F) << top;
    }
}

TEST_F(ObstacleShapeTest, TheStepsOfSteepSurfacesOnlyCount) {
    world.Add({-5.0F, 0.0F, 1.0F}, {5.0F, 0.0F, 3.0F});   // a flat sheet on the ground: nothing to step over
    EXPECT_FALSE(Measure().present);
}

TEST_F(ObstacleShapeTest, ATopThatGoesOnPastTheScanIsUnboundedWithNoLanding) {
    world.Add({-1.0F, 0.0F, 1.0F}, {1.0F, 1.0F, 20.0F});
    const ObstacleShape shape = Measure();
    ASSERT_TRUE(shape.present);
    EXPECT_TRUE(shape.depthUnbounded);
    EXPECT_NEAR(shape.depth, settings.maxDepth, 0.11F);
    EXPECT_FALSE(shape.hasLanding);
}

TEST_F(ObstacleShapeTest, AWallTallerThanTheScanSaysSo) {
    world.Add({-3.0F, 0.0F, 1.0F}, {3.0F, 8.0F, 1.2F});
    const ObstacleShape shape = Measure();
    ASSERT_TRUE(shape.present);
    EXPECT_TRUE(shape.tallerThanScan);
    EXPECT_FLOAT_EQ(shape.height, settings.maxHeight);
    EXPECT_FALSE(shape.hasLanding);
}

TEST_F(ObstacleShapeTest, AWideFaceIsOnlyAsWideAsTheScanFollowedIt) {
    world.Add({-10.0F, 0.0F, 1.0F}, {10.0F, 1.0F, 1.5F});
    const ObstacleShape shape = Measure();
    ASSERT_TRUE(shape.present);
    EXPECT_TRUE(shape.widthBeyondScan);
    EXPECT_NEAR(shape.width, settings.maxWidth, 0.11F);
}

TEST_F(ObstacleShapeTest, ARaisedLandingAndALowerLandingAreTold) {
    world.Add({-1.0F, 0.0F, 1.0F}, {1.0F, 1.0F, 1.5F});
    world.Add({-5.0F, 0.0F, 1.5F}, {5.0F, 0.0F, 1.6F});
    // Behind the box the ground is a step up of 0.4 m only 0.5 m further: the landing space is short.
    world.Add({-5.0F, 0.0F, 2.0F}, {5.0F, 0.4F, 50.0F});
    const ObstacleShape shape = Measure();
    ASSERT_TRUE(shape.present);
    EXPECT_TRUE(shape.hasLanding);
    EXPECT_NEAR(shape.landingHeight, 0.0F, 0.01F);
    EXPECT_NEAR(shape.landingSpace, 0.5F, 0.11F);
}

TEST_F(ObstacleShapeTest, AnObstacleOverheadLeavesTheClearanceAboveTheTop) {
    world.Add({-1.0F, 0.0F, 1.0F}, {1.0F, 0.8F, 1.6F});
    world.Add({-2.0F, 1.5F, 1.0F}, {2.0F, 2.0F, 3.0F});   // a beam 0.7 m above the top
    const ObstacleShape shape = Measure();
    ASSERT_TRUE(shape.present);
    EXPECT_NEAR(shape.height, 0.8F, 0.01F);
    EXPECT_NEAR(shape.clearanceAbove, 0.7F, 0.06F);
}

TEST_F(ObstacleShapeTest, TheHeadingTurnsTheMeasurement) {
    world.Add({1.0F, 0.0F, -1.0F}, {1.5F, 0.6F, 1.0F});   // to the +X side
    EXPECT_FALSE(Measure(0.0F).present);
    const ObstacleShape shape = Measure(kQuarterTurn);
    ASSERT_TRUE(shape.present);
    EXPECT_NEAR(shape.distance, 1.0F, 0.01F);
    EXPECT_NEAR(shape.height, 0.6F, 0.01F);
    EXPECT_NEAR(shape.width, 2.0F, 0.2F);
}

TEST_F(ObstacleShapeTest, ARayFunctionThatIsMissingOrANonFiniteInputGivesAnEmptyShape) {
    EXPECT_FALSE(MeasureObstacle(Vector3{}, 0.0F, settings, ProbeRayFn{}).present);
    EXPECT_FALSE(MeasureObstacle(Vector3{std::nanf(""), 0.0F, 0.0F}, 0.0F, settings, Cast()).present);
    EXPECT_FALSE(MeasureObstacle(Vector3{}, std::nanf(""), settings, Cast()).present);
    EXPECT_FALSE(MeasureGap(Vector3{}, 0.0F, settings, ProbeRayFn{}).present);
}

// Gaps ----------------------------------------------------------------------------------------------------------

TEST_F(ObstacleShapeTest, AGapInTheGroundIsMeasuredWithItsFarSide) {
    world.Clear();
    world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 2.0F});
    world.Add({-50.0F, -1.0F, 3.5F}, {50.0F, 0.0F, 50.0F});
    const GapShape gap = MeasureTheGap();
    ASSERT_TRUE(gap.present);
    EXPECT_NEAR(gap.distance, 2.0F, 0.15F);
    EXPECT_NEAR(gap.width, 1.5F, 0.15F);
    EXPECT_TRUE(gap.hasFarSide);
    EXPECT_NEAR(gap.farHeight, 0.0F, 0.01F);
    EXPECT_TRUE(gap.bottomless);
    EXPECT_FLOAT_EQ(gap.drop, settings.gapDepthRange);
}

TEST_F(ObstacleShapeTest, APitWithAFloorHasADepth) {
    world.Clear();
    world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 2.0F});
    world.Add({-50.0F, -1.0F, 3.0F}, {50.0F, 0.0F, 50.0F});
    world.Add({-50.0F, -3.0F, 2.0F}, {50.0F, -2.0F, 3.0F});   // a floor 2 m down
    const GapShape gap = MeasureTheGap();
    ASSERT_TRUE(gap.present);
    EXPECT_FALSE(gap.bottomless);
    EXPECT_NEAR(gap.drop, 2.0F, 0.01F);
    EXPECT_NEAR(gap.width, 1.0F, 0.15F);
}

TEST_F(ObstacleShapeTest, AGroundThatNeverComesBackHasNoFarSide) {
    world.Clear();
    world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 2.0F});
    const GapShape gap = MeasureTheGap();
    ASSERT_TRUE(gap.present);
    EXPECT_FALSE(gap.hasFarSide);
    EXPECT_NEAR(gap.distance, 2.0F, 0.15F);
}

TEST_F(ObstacleShapeTest, AStepDownIsNotAGapUnlessItIsDeepEnough) {
    world.Clear();
    world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 2.0F});
    world.Add({-50.0F, -1.0F, 2.0F}, {50.0F, -0.3F, 50.0F});   // 0.3 m down: a step
    EXPECT_FALSE(MeasureTheGap().present);
}

TEST_F(ObstacleShapeTest, NoGroundUnderTheFeetMeasuresNothing) {
    world.Clear();
    EXPECT_FALSE(MeasureTheGap().present);
}

TEST_F(ObstacleShapeTest, ACurbAheadOfAGapIsNotMistakenForTheGap) {
    world.Add({-1.0F, 0.0F, 1.0F}, {1.0F, 0.3F, 1.2F});   // a low block on the ground
    EXPECT_FALSE(MeasureTheGap().present);
}

// Names and settings --------------------------------------------------------------------------------------------

TEST(PoseDriveShapeNames, EveryNameReadsAndNoOtherName) {
    SurroundingShape shape;
    shape.obstacle.present = true;
    shape.obstacle.height = 1.25F;
    shape.gap.width = 2.5F;
    double value = 0.0;
    ASSERT_TRUE(ShapeValue(shape, "obstacle.height", value));
    EXPECT_DOUBLE_EQ(value, 1.25);
    ASSERT_TRUE(ShapeValue(shape, "gap.width", value));
    EXPECT_DOUBLE_EQ(value, 2.5);
    ASSERT_TRUE(ShapeValue(shape, "obstacle.present", value));
    EXPECT_DOUBLE_EQ(value, 1.0);
    EXPECT_FALSE(ShapeValue(shape, "obstacle.colour", value));
    EXPECT_FALSE(ShapeValue(shape, "env.wallDistance", value));
    for (const std::string_view name : ShapeNames()) {
        EXPECT_TRUE(IsShapeName(name)) << name;
    }
    EXPECT_EQ(ShapeNames().size(), 12U);
}

TEST(PoseDriveShapeNames, SettingsThatCannotWorkAreRefusedWithTheReason) {
    EXPECT_TRUE(ValidateShapeSettings(ShapeSettings{}).empty());
    ShapeSettings bad;
    bad.faceHeights.clear();
    EXPECT_NE(ValidateShapeSettings(bad).find("faceHeights"), std::string::npos);
    bad = ShapeSettings{};
    bad.step = 0.0F;
    EXPECT_NE(ValidateShapeSettings(bad).find("step"), std::string::npos);
    bad = ShapeSettings{};
    bad.step = 0.02F;
    bad.gapRange = 100.0F;
    EXPECT_NE(ValidateShapeSettings(bad).find("4000"), std::string::npos);
    bad = ShapeSettings{};
    bad.maxHeight = std::nanf("");
    EXPECT_FALSE(ValidateShapeSettings(bad).empty());
    bad = ShapeSettings{};
    bad.faceHeights = {0.5F, -1.0F};
    EXPECT_FALSE(ValidateShapeSettings(bad).empty());
    // Settings that cannot work measure nothing instead of looping.
    Testing::FakeWorld world;
    world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 50.0F});
    bad = ShapeSettings{};
    bad.step = 0.0F;
    const auto cast = [&world](const Vector3& o, const Vector3& d, const float r, ProbeHit& h) { return world.Cast(o, d, r, h); };
    EXPECT_FALSE(MeasureObstacle(Vector3{}, 0.0F, bad, cast).present);
    EXPECT_FALSE(MeasureGap(Vector3{}, 0.0F, bad, cast).present);
}

} // namespace
} // namespace AE::PoseDrive
