// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment.h"

#include "posedrive_fake_world.h"

#include <limits>
#include <numbers>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Testing::FakeWorld;

ProbeRayFn Caster(const FakeWorld& world) {
    return [&world](const Math::Vector3& origin, const Math::Vector3& direction, const float range, ProbeHit& hit) {
        return world.Cast(origin, direction, range, hit);
    };
}

FakeWorld Floor() {
    FakeWorld world;
    world.Add({-50.0F, -1.0F, -50.0F}, {50.0F, 0.0F, 50.0F});
    return world;
}

TEST(PoseDriveEnvironment, OnOpenGroundNothingIsNearButTheFloor) {
    const FakeWorld world = Floor();
    const EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_NEAR(sample.groundHeight, 0.0F, 1.0e-4F);
    EXPECT_NEAR(sample.slopeDegrees, 0.0F, 1.0e-3F);
    ProbeSettings defaults;
    EXPECT_FLOAT_EQ(sample.wallDistance, defaults.wallRange);
    EXPECT_FLOAT_EQ(sample.obstacleHeight, 0.0F);
    EXPECT_FLOAT_EQ(sample.headClearance, defaults.ceilingRange);
    EXPECT_NEAR(sample.dropAhead, 0.0F, 1.0e-4F);
}

TEST(PoseDriveEnvironment, TheHeightAboveTheGroundIsMeasuredFromTheFeet) {
    const FakeWorld world = Floor();
    const EnvironmentSample sample = ProbeEnvironment({0.0F, 1.25F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_NEAR(sample.groundHeight, 1.25F, 1.0e-4F) << "airborne by a metre and a quarter";
    const EnvironmentSample far = ProbeEnvironment({0.0F, 10.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_FLOAT_EQ(far.groundHeight, ProbeSettings{}.groundRange) << "no ground in range reads as the range";
}

TEST(PoseDriveEnvironment, AWallAheadIsFoundWithItsDistanceAndHeight) {
    FakeWorld world = Floor();
    world.Add({-2.0F, 0.0F, 1.5F}, {2.0F, 1.2F, 2.0F});   // a 1.2 m wall, 1.5 m ahead along +Z
    EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_NEAR(sample.wallDistance, 1.5F, 1.0e-4F);
    EXPECT_NEAR(sample.obstacleHeight, 1.2F, 1.0e-3F);

    // Turned away from it the wall is not ahead.
    sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, std::numbers::pi_v<float>, {}, Caster(world));
    EXPECT_FLOAT_EQ(sample.wallDistance, ProbeSettings{}.wallRange);
    EXPECT_FLOAT_EQ(sample.obstacleHeight, 0.0F);

    // Turned a quarter, toward +X, it is a wall to the side: nothing there.
    sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.5F * std::numbers::pi_v<float>, {}, Caster(world));
    EXPECT_GT(sample.wallDistance, 1.9F);
}

TEST(PoseDriveEnvironment, WallsToTheSidesAreFoundOnTheCorrectHand) {
    FakeWorld world = Floor();
    world.Add({0.8F, 0.0F, -2.0F}, {1.0F, 2.0F, 2.0F});    // a wall 0.8 m to +X, tall enough for the waist ray
    EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_NEAR(sample.wallRight, 0.8F, 1.0e-4F) << "facing +Z, +X is the right hand";
    EXPECT_FLOAT_EQ(sample.wallLeft, ProbeSettings{}.sideRange);
    EXPECT_FLOAT_EQ(sample.wallDistance, ProbeSettings{}.wallRange) << "nothing ahead";

    // Turned around, the same wall is on the left.
    sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, std::numbers::pi_v<float>, {}, Caster(world));
    EXPECT_NEAR(sample.wallLeft, 0.8F, 1.0e-3F);
    EXPECT_FLOAT_EQ(sample.wallRight, ProbeSettings{}.sideRange);

    // A wall farther than the side range is not reported, and a step below the waist is not a wall.
    ProbeSettings near;
    near.sideRange = 0.5F;
    EXPECT_FLOAT_EQ(ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, near, Caster(world)).wallRight, 0.5F);
    FakeWorld step = Floor();
    step.Add({0.5F, 0.0F, -2.0F}, {1.0F, 0.3F, 2.0F});
    EXPECT_FLOAT_EQ(ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(step)).wallRight, ProbeSettings{}.sideRange);
}

TEST(PoseDriveEnvironment, AWallTallerThanTheLimitReadsAsTheLimit) {
    FakeWorld world = Floor();
    world.Add({-2.0F, 0.0F, 1.0F}, {2.0F, 5.0F, 1.5F});
    const EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_NEAR(sample.wallDistance, 1.0F, 1.0e-4F);
    EXPECT_FLOAT_EQ(sample.obstacleHeight, ProbeSettings{}.maxObstacleHeight);
}

TEST(PoseDriveEnvironment, AStepBelowTheWaistIsNotAWall) {
    FakeWorld world = Floor();
    world.Add({-2.0F, 0.0F, 0.8F}, {2.0F, 0.3F, 2.0F});   // a 0.3 m step: below the waist ray, so no wall
    const EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_FLOAT_EQ(sample.wallDistance, ProbeSettings{}.wallRange);
    EXPECT_FLOAT_EQ(sample.obstacleHeight, 0.0F);
}

TEST(PoseDriveEnvironment, TheCeilingAboveLeavesTheHeadClearance) {
    FakeWorld world = Floor();
    world.Add({-3.0F, 1.0F, -3.0F}, {3.0F, 1.5F, 3.0F});   // a low ceiling, 1 m up (a slide-under)
    const EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_NEAR(sample.headClearance, 1.0F, 1.0e-3F);
}

TEST(PoseDriveEnvironment, AnEdgeAheadShowsAsADrop) {
    FakeWorld world;
    world.Add({-5.0F, -1.0F, -5.0F}, {5.0F, 0.0F, 0.3F});   // the floor ends 0.3 m ahead
    world.Add({-5.0F, -3.0F, 0.3F}, {5.0F, -2.0F, 5.0F});   // and the ground below is 2 m down
    const EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_NEAR(sample.groundHeight, 0.0F, 1.0e-4F);
    EXPECT_NEAR(sample.dropAhead, 2.0F, 1.0e-3F);
}

TEST(PoseDriveEnvironment, ASlopeIsMeasuredInDegreesFromTheNormal) {
    // The fake world has axis-aligned boxes only, so the slope comes from a normal the caster reports.
    const ProbeRayFn slope = [](const Math::Vector3&, const Math::Vector3& direction, const float, ProbeHit& hit) {
        if (direction.y >= 0.0F) {
            return false;
        }
        hit.distance = 0.5F;
        hit.normal = Math::Vector3{0.0F, 0.8660254F, 0.5F};   // 30 degrees
        return true;
    };
    const EnvironmentSample sample = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, slope);
    EXPECT_NEAR(sample.slopeDegrees, 30.0F, 1.0e-2F);
}

TEST(PoseDriveEnvironment, WithoutARayOrWithBadInputTheSampleIsTheRanges) {
    const EnvironmentSample none = ProbeEnvironment({0.0F, 0.0F, 0.0F}, 0.0F, {}, ProbeRayFn{});
    EXPECT_FLOAT_EQ(none.wallDistance, ProbeSettings{}.wallRange);
    const FakeWorld world = Floor();
    const EnvironmentSample bad = ProbeEnvironment({std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F}, 0.0F, {}, Caster(world));
    EXPECT_FLOAT_EQ(bad.groundHeight, ProbeSettings{}.groundRange);
}

TEST(PoseDriveEnvironment, TheNumbersHaveNamesForCategories) {
    EnvironmentSample sample;
    sample.wallDistance = 1.5F;
    sample.dropAhead = 2.0F;
    double value = 0.0;
    EXPECT_TRUE(EnvironmentValue(sample, "env.wallDistance", value));
    EXPECT_DOUBLE_EQ(value, 1.5);
    EXPECT_TRUE(EnvironmentValue(sample, "env.dropAhead", value));
    EXPECT_DOUBLE_EQ(value, 2.0);
    EXPECT_FALSE(EnvironmentValue(sample, "env.nothing", value));
    EXPECT_FALSE(EnvironmentValue(sample, "wallDistance", value));
    for (const char* name : {"env.groundHeight", "env.slope", "env.wallDistance", "env.obstacleHeight", "env.headClearance", "env.dropAhead", "env.wallLeft", "env.wallRight"}) {
        EXPECT_TRUE(IsEnvironmentName(name)) << name;
    }
    EXPECT_FALSE(IsEnvironmentName("env."));
}

} // namespace
TEST(PoseDriveEnvironment, EveryListedNameIsAnEnvironmentNumberAndTheListIsComplete) {
    EXPECT_EQ(EnvironmentNames().size(), 8U);
    for (const std::string_view name : EnvironmentNames()) {
        EXPECT_TRUE(IsEnvironmentName(name)) << name;
    }
}

} // namespace AE::PoseDrive
