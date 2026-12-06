// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment_scene.h"

#include <cmath>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

constexpr float kPi = 3.14159265F;

SceneBox Floor() {
    return SceneBox{"floor", {0.0F, -0.5F, 0.0F}, {60.0F, 1.0F, 60.0F}, 0.0F};
}

TEST(EnvironmentSceneTest, ARayHitsTheNearestFaceAndReportsItsNormal) {
    const ProbeRayFn cast = SceneRayCaster({Floor(), SceneBox{"wall", {0.0F, 1.0F, 3.0F}, {4.0F, 2.0F, 1.0F}, 0.0F}});
    ProbeHit hit;
    ASSERT_TRUE(cast({0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 10.0F, hit));
    EXPECT_NEAR(hit.distance, 2.5F, 1.0e-4F);
    EXPECT_NEAR(hit.normal.z, -1.0F, 1.0e-5F);
    EXPECT_NEAR(hit.point.z, 2.5F, 1.0e-4F);
    ASSERT_TRUE(cast({0.0F, 1.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 10.0F, hit));
    EXPECT_NEAR(hit.distance, 1.0F, 1.0e-4F);
    EXPECT_NEAR(hit.normal.y, 1.0F, 1.0e-5F);
    // Too short, a miss to the side, and the other way.
    EXPECT_FALSE(cast({0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 2.0F, hit));
    EXPECT_FALSE(cast({5.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 10.0F, hit));
    EXPECT_FALSE(cast({0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, -1.0F}, 10.0F, hit));
}

TEST(EnvironmentSceneTest, ARayThatStartsInsideASolidHitsItAtDistanceZero) {
    const ProbeRayFn cast = SceneRayCaster({SceneBox{"block", {0.0F, 0.0F, 0.0F}, {2.0F, 2.0F, 2.0F}, 0.0F}});
    ProbeHit hit;
    ASSERT_TRUE(cast({0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 10.0F, hit));
    EXPECT_EQ(hit.distance, 0.0F);
    EXPECT_EQ(hit.normal.z, -1.0F);
}

TEST(EnvironmentSceneTest, ATurnedBoxIsHitOnItsTurnedFace) {
    // A 2 x 2 x 2 box turned a quarter turn about +Y is the same box; one turned 45 degrees shows a corner first.
    const ProbeRayFn square = SceneRayCaster({SceneBox{"b", {0.0F, 0.0F, 5.0F}, {2.0F, 2.0F, 2.0F}, kPi * 0.5F}});
    ProbeHit hit;
    ASSERT_TRUE(square({0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 20.0F, hit));
    EXPECT_NEAR(hit.distance, 4.0F, 1.0e-3F);
    const ProbeRayFn corner = SceneRayCaster({SceneBox{"b", {0.0F, 0.0F, 5.0F}, {2.0F, 2.0F, 2.0F}, kPi * 0.25F}});
    ASSERT_TRUE(corner({0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 20.0F, hit));
    EXPECT_NEAR(hit.distance, 5.0F - std::sqrt(2.0F), 1.0e-3F);
    // A wide plank turned a quarter turn is wide along x instead of z: the ray along z meets its narrow end.
    const ProbeRayFn plank = SceneRayCaster({SceneBox{"p", {0.0F, 0.0F, 5.0F}, {6.0F, 2.0F, 1.0F}, kPi * 0.5F}});
    ASSERT_TRUE(plank({0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 20.0F, hit));
    EXPECT_NEAR(hit.distance, 2.0F, 1.0e-3F);
}

TEST(EnvironmentSceneTest, TheProfilesProbesMeasureTheScene) {
    EnvironmentProfile profile;
    profile.id = "yard";
    profile.scene = {Floor(), SceneBox{"wall", {0.0F, 0.5F, 2.0F}, {4.0F, 1.0F, 0.4F}, 0.0F}};
    const SceneMeasurement near = MeasureScene(profile, {0.0F, 0.0F, 0.0F}, 0.0F);
    EXPECT_NEAR(near.environment.wallDistance, 1.8F, 1.0e-3F);
    EXPECT_NEAR(near.environment.obstacleHeight, 1.0F, 0.15F);
    EXPECT_NEAR(near.environment.groundHeight, 0.0F, 1.0e-3F);
    ASSERT_TRUE(near.shape.obstacle.present);
    EXPECT_NEAR(near.shape.obstacle.distance, 1.8F, 1.0e-3F);
    EXPECT_NEAR(near.shape.obstacle.height, 1.0F, 0.15F);
    EXPECT_NEAR(near.shape.obstacle.depth, 0.4F, 0.15F);
    // Facing away, nothing is ahead; the same character turned toward +X sees only the open floor.
    const SceneMeasurement away = MeasureScene(profile, {0.0F, 0.0F, 0.0F}, kPi);
    EXPECT_FALSE(away.shape.obstacle.present);
    EXPECT_NEAR(away.environment.obstacleHeight, 0.0F, 1.0e-3F);
    // A bigger wall range in the profile sees a wall the default does not.
    profile.scene[1].center.z = 6.0F;
    EXPECT_NEAR(MeasureScene(profile, {0.0F, 0.0F, 0.0F}, 0.0F).environment.wallDistance, profile.probe.wallRange, 1.0e-3F);
    profile.probe.wallRange = 8.0F;
    EXPECT_NEAR(MeasureScene(profile, {0.0F, 0.0F, 0.0F}, 0.0F).environment.wallDistance, 5.8F, 1.0e-3F);
}

TEST(EnvironmentSceneTest, AGapInTheFloorIsMeasured) {
    EnvironmentProfile profile;
    profile.id = "pit";
    profile.scene = {SceneBox{"near", {0.0F, -0.5F, -3.0F}, {10.0F, 1.0F, 8.0F}, 0.0F},
                     SceneBox{"far", {0.0F, -0.5F, 9.0F}, {10.0F, 1.0F, 8.0F}, 0.0F}};
    const SceneMeasurement measured = MeasureScene(profile, {0.0F, 0.0F, 0.0F}, 0.0F);
    ASSERT_TRUE(measured.shape.gap.present);
    EXPECT_NEAR(measured.shape.gap.distance, 1.0F, 0.15F);
    EXPECT_NEAR(measured.shape.gap.width, 4.0F, 0.3F);
    EXPECT_TRUE(measured.shape.gap.hasFarSide);
}

} // namespace
} // namespace AE::PoseDrive
