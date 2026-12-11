// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include <gtest/gtest.h>

#include "../Modules/Library/Internal/posedrive_preview_trajectory.h"

#include <limits>

namespace AE::PoseDrive {
namespace {

class MovingClip final : public PoseClip {
public:
    const std::string& Id() const noexcept override { return id; }
    double Duration() const noexcept override { return 2.0; }
    bool Skeletal() const noexcept override { return true; }
    bool Conformed() const noexcept override { return false; }
    const std::vector<ClipBone>& Bones() const noexcept override { return bones; }
    bool SampleLocal(double time, bool looping, std::vector<LocalTransform>& out) const override {
        if (looping) time -= 2.0 * std::floor(time / 2.0);
        time = std::clamp(time, 0.0, 2.0);
        out.assign(2U, LocalTransform{});
        out[0].position.z = static_cast<float>(2.0 * time);
        out[1].position.z = 0.5F;
        return true;
    }
private:
    std::string id{"Walk"};
    std::vector<ClipBone> bones{{"Track", -1, {}}, {"Hips", 0, {}}};
};

PoseSchema SchemaOf(ChannelKind kind, std::vector<float> offsets) {
    PoseSchema schema;
    schema.rootJoint = "Hips";
    FeatureChannel channel;
    channel.kind = kind;
    channel.offsetsSeconds = std::move(offsets);
    schema.channels.push_back(std::move(channel));
    return schema;
}

TEST(PreviewTrajectoryTest, PathMarkersAndFacingAreIndependentLineGeometry) {
    const auto lines = DrawPreviewTrajectory({
        {-0.5, 0.0F, -1.0F, true, std::nullopt},
        {0.0, 0.0F, 0.0F, true, std::nullopt},
        {0.5, 0.0F, 1.0F, false, std::array{0.0F, 1.0F}},
    });
    ASSERT_EQ(lines.size(), 24U);
    EXPECT_FLOAT_EQ(lines[10].width, 3.0F);
    EXPECT_FLOAT_EQ(lines[10].color[2], 1.0F);
    EXPECT_FLOAT_EQ(lines[21].to[2], 1.26F);
    EXPECT_FLOAT_EQ(lines[21].color[0], 1.0F);
}

TEST(PreviewTrajectoryTest, UsesSchemaRootAndCarriesAForwardSampleAcrossALoop) {
    const MovingClip clip;
    const auto schema = SchemaOf(ChannelKind::TrajectoryPosition, {0.25F, 0.25F, std::numeric_limits<float>::quiet_NaN()});
    const auto lines = PreviewTrajectory(clip, schema, 1.9, true);
    ASSERT_EQ(lines.size(), 21U);
    EXPECT_NEAR(lines[10].from[2], 0.5F, 0.001F);
    EXPECT_NEAR(lines[10].to[2], 1.0F, 0.001F);
    EXPECT_FLOAT_EQ(lines[10].color[0], 1.0F);
}

TEST(PreviewTrajectoryTest, FacingOnlyHasNoExtraPathAndMirrorsWithPreview) {
    const MovingClip clip;
    const auto schema = SchemaOf(ChannelKind::TrajectoryFacing, {0.25F});
    const auto lines = PreviewTrajectory(clip, schema, 0.5, false, 2.0F, false, true);
    ASSERT_EQ(lines.size(), 3U);
    EXPECT_FLOAT_EQ(lines[0].from[0], 2.0F);
    EXPECT_NEAR(lines[0].from[2], -1.0F, 0.001F);
    EXPECT_NEAR(lines[0].to[2], -1.26F, 0.001F);
}

TEST(PreviewTrajectoryTest, MissingRootOrTrajectoryChannelsDrawNothing) {
    const MovingClip clip;
    auto schema = SchemaOf(ChannelKind::JointPosition, {0.25F});
    EXPECT_TRUE(PreviewTrajectory(clip, schema, 0.5, false).empty());
    schema.channels[0].kind = ChannelKind::TrajectoryPosition;
    schema.rootJoint = "Missing";
    EXPECT_TRUE(PreviewTrajectory(clip, schema, 0.5, false).empty());
}

} // namespace
} // namespace AE::PoseDrive
