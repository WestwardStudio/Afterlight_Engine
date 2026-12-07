// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_build_key.h"

#include "posedrive_api.h"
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

TEST(PoseDriveBuildKeyTest, TheSameInputsGiveTheSameNonZeroKey) {
    SKIP_WITHOUT_RUST();
    const PlainClip walk = WalkClip();
    const std::vector<BuildClip> clips{BuildClip{&walk, true, 1U, {}}};
    const std::uint64_t first = KeyOf(WalkSchema(), Fixed(), clips);
    EXPECT_NE(first, 0U);
    EXPECT_EQ(first, KeyOf(WalkSchema(), Fixed(), clips));
}

TEST(PoseDriveBuildKeyTest, AnyInputThatChangesTheDatabaseChangesTheKey) {
    SKIP_WITHOUT_RUST();
    const PlainClip walk = WalkClip();
    const PlainClip faster = WalkClip("walk", 2.0F);
    const PlainClip renamed = WalkClip("walk-2");
    const std::vector<BuildClip> base{BuildClip{&walk, true, 1U, {}}};
    const std::uint64_t key = KeyOf(WalkSchema(), Fixed(), base);

    EXPECT_NE(key, KeyOf(WalkSchema(), Fixed(), {BuildClip{&faster, true, 1U, {}}})) << "the motion";
    EXPECT_NE(key, KeyOf(WalkSchema(), Fixed(), {BuildClip{&renamed, true, 1U, {}}})) << "the clip id";
    EXPECT_NE(key, KeyOf(WalkSchema(), Fixed(), {BuildClip{&walk, false, 1U, {}}})) << "looping";
    EXPECT_NE(key, KeyOf(WalkSchema(), Fixed(), {BuildClip{&walk, true, 2U, {}}})) << "tags";
    EXPECT_NE(key, KeyOf(WalkSchema(), Fixed(), {BuildClip{&walk, true, 1U, {TagRange{0.5F, 1.0F, 2U}}}})) << "tag ranges";
    EXPECT_NE(key, KeyOf(WalkSchema(), Fixed(), {BuildClip{&walk, true, 1U, {}}, BuildClip{&renamed, true, 1U, {}}})) << "one more clip";

    PoseSchema weighted = WalkSchema();
    weighted.channels[0].weight = 2.0F;
    EXPECT_NE(key, KeyOf(weighted, Fixed(), base)) << "channel weight";
    PoseSchema rate = WalkSchema();
    rate.sampleRate = 20.0F;
    EXPECT_NE(key, KeyOf(rate, Fixed(), base)) << "sample rate";

    BuildOptions packed = Fixed();
    packed.quantization = Native::Quantization::Float16;
    EXPECT_NE(key, KeyOf(WalkSchema(), packed, base)) << "quantization";
    BuildOptions indexed = Fixed();
    indexed.index = IndexChoice::KdTree;
    EXPECT_NE(key, KeyOf(WalkSchema(), indexed, base)) << "index";
}

TEST(PoseDriveBuildKeyTest, TheBuilderWritesTheKeyAThinkingCallWouldCompute) {
    SKIP_WITHOUT_RUST();
    const PlainClip walk = WalkClip();
    const PlainClip other = WalkClip("run", 2.0F);
    const std::vector<BuildClip> clips{BuildClip{&walk, true, 1U, {}}, BuildClip{&other, false, 2U, {TagRange{0.0F, 1.0F, 1U}}}};
    PoseDatabase database;
    ASSERT_TRUE(BuildPoseDatabase(WalkSchema(), clips, Fixed(), database).IsOk());
    EXPECT_NE(database.BuildKey(), 0U);
    EXPECT_EQ(database.BuildKey(), KeyOf(WalkSchema(), Fixed(), clips));

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "posedrive_buildkey.pddb";
    ASSERT_TRUE(database.Save(path).IsOk());
    PoseDatabase loaded;
    const DatabaseResult result = PoseDatabase::Load(path, loaded);
    std::filesystem::remove(path);
    ASSERT_TRUE(result.IsOk()) << result.message;
    EXPECT_EQ(loaded.BuildKey(), database.BuildKey());
}

TEST(PoseDriveBuildKeyTest, AnIncrementalUpdateCarriesNoKey) {
    SKIP_WITHOUT_RUST();
    const PlainClip walk = WalkClip();
    const PlainClip other = WalkClip("run", 2.0F);
    const std::vector<BuildClip> first{BuildClip{&walk, true, 1U, {}}};
    PoseDatabase base;
    ASSERT_TRUE(BuildPoseDatabase(WalkSchema(), first, Fixed(), base).IsOk());
    ASSERT_NE(base.BuildKey(), 0U);
    const std::vector<BuildClip> add{BuildClip{&other, true, 1U, {}}};
    PoseDatabase updated;
    ASSERT_TRUE(UpdatePoseDatabase(base, add, {}, Fixed(), updated).IsOk());
    EXPECT_EQ(updated.BuildKey(), 0U);
}

TEST(PoseDriveBuildKeyTest, MetadataCarriesTheKeyOnlyWhenThereIsOne) {
    const PoseSchema schema = WalkSchema();
    const std::vector<DatabaseClip> clips{{"walk", true}};
    const std::string plain = MakeDatabaseMetadata(schema, clips);
    EXPECT_EQ(plain.find("buildKey"), std::string::npos);
    const std::string keyed = MakeDatabaseMetadata(schema, clips, 0x0123456789ABCDEFULL);
    EXPECT_NE(keyed.find("0123456789abcdef"), std::string::npos);
}

TEST(PoseDriveBuildKeyTest, SkipIfCurrentDoesNotBuildTwiceAndRebuildsAfterAChange) {
    SKIP_WITHOUT_RUST();
    auto walk = std::make_shared<PlainClip>(WalkClip());
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "posedrive_skip.pddb";
    std::filesystem::remove(path);
    const auto request = [&](const std::shared_ptr<const PoseClip>& clip, const bool skip) {
        Api::BuildRequest plan;
        plan.schema = WalkSchema();
        plan.quantization = "float32";
        plan.index = "linear";
        plan.clips.push_back(Api::BuildClip{clip, true, 1U});
        plan.output = path;
        plan.skipIfCurrent = skip;
        return plan;
    };
    const auto run = [](Api::BuildRequest plan) {
        const std::shared_ptr<Api::IBuild> build = Api::StartBuild(std::move(plan));
        EXPECT_NE(build, nullptr);
        Api::BuildReport report;
        if (build == nullptr) {
            return report;
        }
        build->Wait();
        EXPECT_TRUE(build->Finish(report));
        return report;
    };

    const Api::BuildReport first = run(request(walk, true));
    ASSERT_TRUE(first.ok) << first.message;
    EXPECT_FALSE(first.upToDate);
    const auto written = std::filesystem::last_write_time(path);

    const Api::BuildReport second = run(request(walk, true));
    EXPECT_TRUE(second.ok);
    EXPECT_TRUE(second.upToDate);
    EXPECT_EQ(second.poses, first.poses);
    EXPECT_EQ(std::filesystem::last_write_time(path), written);

    const Api::BuildReport forced = run(request(walk, false));
    EXPECT_TRUE(forced.ok);
    EXPECT_FALSE(forced.upToDate);

    const auto faster = std::make_shared<PlainClip>(WalkClip("walk", 2.0F));
    const Api::BuildReport changed = run(request(faster, true));
    EXPECT_TRUE(changed.ok);
    EXPECT_FALSE(changed.upToDate);
    std::filesystem::remove(path);
}

} // namespace
} // namespace AE::PoseDrive
