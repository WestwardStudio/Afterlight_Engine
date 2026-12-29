// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <gtest/gtest.h>

#include "editor_retarget_plan.h"
#include "retarget_test_rig.h"
#include "Support/test_scratch.h"

namespace AE::Editor {
TEST(RetargetPlanTest, BodyCorePlansModelAndAnimationsTogether) {
    const auto dir = Tests::MakeTestCaseDirectory("body_core");
    const auto model = dir / "hero.asset";
    const std::vector<std::filesystem::path> animations{dir / "walk.acast"};
    const Retarget::TestRig::TPoseRig rig;
    ASSERT_TRUE(Asset::SaveMeshAsset(Retarget::TestRig::MakeMesh(rig), model));
    ASSERT_TRUE(Asset::SaveAnimationClipAsset(Retarget::TestRig::MakeClip(rig, "walk"), animations[0]));
    const auto plan = PlanRetarget(model, animations);
    ASSERT_TRUE(plan.modelReadable) << plan.modelError;
    ASSERT_EQ(plan.animations.size(), 1U);
    EXPECT_EQ(plan.animations.front().file, animations.front());
    EXPECT_GT(plan.bonesToAdd, 0U);
    EXPECT_EQ(plan.bonesToAdd, plan.Count(Retarget::JointStatus::Missing));
    for (const auto& row : plan.joints) EXPECT_EQ(row.willMake, row.characterName.empty());
    EXPECT_EQ(plan.joints.size(), 187U);
}
} // namespace AE::Editor
