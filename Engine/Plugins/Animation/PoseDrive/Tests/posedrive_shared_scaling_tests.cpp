// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_shared_scaling.h"

#include "posedrive_build_key.h"

#include "posedrive_test_clip.h"

#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Testing::PlainClip;

#define SKIP_WITHOUT_RUST()                                  \
    if (!Native::IsAvailable()) {                            \
        GTEST_SKIP() << "the Rust core is not in this build"; \
    }

PlainClip WalkClip(const std::string& id = "walk", const float speed = 1.0F) {
    PlainClip clip;
    clip.clipId = id;
    clip.durationSeconds = 3.0;
    clip.conformed = true;
    clip.rest = {Testing::RestBone{"Hips", -1, {0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}},
                 Testing::RestBone{"LeftFoot", 0, {0.2F, -0.9F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};
    const LocalTransform start{{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}};
    const LocalTransform end{{0.0F, 1.0F, 3.0F * speed}, {}, {1.0F, 1.0F, 1.0F}};
    clip.bones = {Testing::Track{"Hips", {{0.0, start}, {3.0, end}}}};
    return clip;
}

PoseSchema WalkSchema() {
    PoseSchema schema;
    schema.id = "key-schema";
    schema.sampleRate = 30.0F;
    schema.rootJoint = "Hips";
    schema.tags = {"walk", "stop"};
    FeatureChannel foot;
    foot.id = "foot";
    foot.kind = ChannelKind::JointPosition;
    foot.joint = "LeftFoot";
    FeatureChannel velocity;
    velocity.id = "velocity";
    velocity.kind = ChannelKind::RootVelocity;
    schema.channels = {foot, velocity};
    return schema;
}

BuildOptions Fixed() {
    BuildOptions options;
    options.index = IndexChoice::Linear;
    return options;
}

std::uint64_t KeyOf(const PoseSchema& schema, const BuildOptions& options, const std::vector<BuildClip>& clips) {
    const BuildKeyResult result = ComputeBuildKey(schema, options, clips);
    EXPECT_TRUE(result.ok) << result.problem;
    return result.key;
}

TEST(PoseDriveSharedScalingTest, SeparateDatabasesNormalizeAlone) {
    SKIP_WITHOUT_RUST();
    const PlainClip walk = WalkClip();
    const PlainClip run = WalkClip("run", 3.0F);
    PoseDatabase a;
    PoseDatabase b;
    const std::vector<BuildClip> walkClips{BuildClip{&walk, true, 1U, {}}};
    const std::vector<BuildClip> runClips{BuildClip{&run, true, 1U, {}}};
    ASSERT_TRUE(BuildPoseDatabase(WalkSchema(), walkClips, Fixed(), a).IsOk());
    ASSERT_TRUE(BuildPoseDatabase(WalkSchema(), runClips, Fixed(), b).IsOk());
    const SharedScaling first = ScalingOf(a);
    const SharedScaling second = ScalingOf(b);
    EXPECT_NE(first.means, second.means);
}

TEST(PoseDriveSharedScalingTest, DatabasesBuiltWithOneScalingMeasureTheSameDistance) {
    SKIP_WITHOUT_RUST();
    const PlainClip walk = WalkClip();
    const PlainClip run = WalkClip("run", 3.0F);
    const std::vector<BuildClip> walkClips{BuildClip{&walk, true, 1U, {}}};
    const std::vector<BuildClip> runClips{BuildClip{&run, true, 1U, {}}};
    const std::vector<BuildClip> all{BuildClip{&walk, true, 1U, {}}, BuildClip{&run, true, 1U, {}}};

    std::string problem;
    const SharedScaling scaling = MakeSharedScaling(WalkSchema(), all, Fixed(), problem);
    ASSERT_FALSE(scaling.means.empty()) << problem;

    PoseDatabase pooled;
    ASSERT_TRUE(BuildPoseDatabase(WalkSchema(), all, Fixed(), pooled).IsOk());
    EXPECT_EQ(scaling.means, ScalingOf(pooled).means);
    EXPECT_EQ(scaling.stds, ScalingOf(pooled).stds);

    BuildOptions options = Fixed();
    options.scaling = &scaling;
    PoseDatabase a;
    PoseDatabase b;
    ASSERT_TRUE(BuildPoseDatabase(WalkSchema(), walkClips, options, a).IsOk());
    ASSERT_TRUE(BuildPoseDatabase(WalkSchema(), runClips, options, b).IsOk());
    EXPECT_EQ(ScalingOf(a).means, scaling.means);
    EXPECT_EQ(ScalingOf(b).stds, scaling.stds);

    // The same raw pose lands on the same normalized numbers in both databases.
    std::vector<float> raw(a.Dimensions(), 0.3F);
    std::vector<float> inA(a.Dimensions());
    std::vector<float> inB(b.Dimensions());
    ASSERT_TRUE(a.NormalizeQuery(raw, inA));
    ASSERT_TRUE(b.NormalizeQuery(raw, inB));
    EXPECT_EQ(inA, inB);

    // A row of the pooled database equals the row of the same sample in a separate one built with the shared scaling.
    std::vector<float> rowPooled(a.Dimensions());
    std::vector<float> rowShared(a.Dimensions());
    ASSERT_TRUE(pooled.ReadRow(5U, rowPooled));
    ASSERT_TRUE(a.ReadRow(5U, rowShared));
    for (std::size_t d = 0U; d < rowPooled.size(); ++d) {
        EXPECT_NEAR(rowPooled[d], rowShared[d], 1.0e-4F) << d;
    }
}

TEST(PoseDriveSharedScalingTest, AScalingOfAnotherLayoutIsRefusedAndTheKeyFollowsTheScaling) {
    SKIP_WITHOUT_RUST();
    const PlainClip walk = WalkClip();
    const std::vector<BuildClip> clips{BuildClip{&walk, true, 1U, {}}};
    std::string problem;
    SharedScaling scaling = MakeSharedScaling(WalkSchema(), clips, Fixed(), problem);
    ASSERT_FALSE(scaling.means.empty()) << problem;

    BuildOptions options = Fixed();
    options.scaling = &scaling;
    const std::uint64_t scaledKey = KeyOf(WalkSchema(), options, clips);
    EXPECT_NE(scaledKey, KeyOf(WalkSchema(), Fixed(), clips));

    SharedScaling other = scaling;
    other.stds[0] *= 2.0F;
    options.scaling = &other;
    EXPECT_NE(scaledKey, KeyOf(WalkSchema(), options, clips));

    PoseSchema narrower = WalkSchema();
    narrower.channels.pop_back();
    PoseDatabase database;
    options.scaling = &scaling;
    EXPECT_EQ(BuildPoseDatabase(narrower, clips, options, database).code, BuildCode::ScalingMismatch);
    SharedScaling broken = scaling;
    broken.stds[0] = 0.0F;
    options.scaling = &broken;
    EXPECT_EQ(BuildPoseDatabase(WalkSchema(), clips, options, database).code, BuildCode::ScalingMismatch);
}

} // namespace
} // namespace AE::PoseDrive
