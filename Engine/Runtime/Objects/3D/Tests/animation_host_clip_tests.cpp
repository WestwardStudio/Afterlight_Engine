// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include <cmath>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "animation_clip_asset.h"
#include "animation_graph.h"
#include "animation_graph_component.h"
#include "skeleton_3d.h"

namespace AE::Scene {
namespace {

// A clip a plugin plays over a character's graph (AnimationHostClip): the graph shows the bone at x = 0 and the host's
// clip at x = 10 (and x = 20 for a second one), so the mix is read off the bone's x.

constexpr std::uint64_t kGraphClip = 7U;
constexpr std::uint64_t kHostClip = 9U;
constexpr std::uint64_t kOtherClip = 11U;

[[nodiscard]] Asset::AnimationClipAsset HoldAt(const float x) {
    Asset::AnimationClipAsset clip;
    clip.durationSeconds = 2.0;
    Asset::AnimationAssetSample a;
    a.pose.position = Math::Vector3{x, 0.0F, 0.0F};
    Asset::AnimationAssetSample b = a;
    b.timeSeconds = 2.0;
    clip.bones.push_back(Asset::AnimationAssetBoneTrack{"Root", {a, b}});
    return clip;
}

/// A clip that moves the bone from x = 0 to x = 2 over its two seconds, so the bone's x is the time.
[[nodiscard]] Asset::AnimationClipAsset Ramp() {
    Asset::AnimationClipAsset clip;
    clip.durationSeconds = 2.0;
    Asset::AnimationAssetSample a;
    Asset::AnimationAssetSample b;
    b.timeSeconds = 2.0;
    b.pose.position = Math::Vector3{2.0F, 0.0F, 0.0F};
    clip.bones.push_back(Asset::AnimationAssetBoneTrack{"Root", {a, b}});
    return clip;
}

class AnimationHostClipTest : public ::testing::Test {
protected:
    AnimationHostClipTest() {
        SkeletonBone root;
        root.name = "Root";
        skeleton.bones = {root};
        AnimationGraphNode clip;
        clip.id = 2U;
        clip.kind = AnimationGraphNodeKind::Clip;
        clip.clip = Asset::AssetGuid{kGraphClip};
        clip.loop = true;
        AnimationGraphNode output;
        output.id = 1U;
        output.kind = AnimationGraphNodeKind::Output;
        output.inputs = {2U};
        graph.nodes = {output, clip};
    }
    float Step(const float dt = 0.1F) {
        EXPECT_TRUE(StepSkeletalAnimationGraph(graph, clipFor, dt, skeleton, AnimationDriverComponent{}));
        return skeleton.pose.front().position.x;
    }
    void Play(const std::uint64_t clip, const double time, const float fade, const float speed = 1.0F, const bool loop = false) {
        AnimationHostClip& host = graph.hostClip;
        host.playRequested = true;
        host.clip = Asset::AssetGuid{clip};
        host.timeSeconds = time;
        host.fadeSeconds = fade;
        host.speed = speed;
        host.loop = loop;
    }

    Skeleton3DComponent skeleton;
    AnimationGraphComponent graph;
    Asset::AnimationClipAsset graphClip = HoldAt(0.0F);
    Asset::AnimationClipAsset hostClip = HoldAt(10.0F);
    Asset::AnimationClipAsset otherClip = HoldAt(20.0F);
    Asset::AnimationClipAsset rampClip = Ramp();
    bool useRamp = false;
    AnimationClipResolver clipFor = [this](const Asset::AssetGuid guid) -> const Asset::AnimationClipAsset* {
        if (guid.value == kGraphClip) {
            return &graphClip;
        }
        if (guid.value == kHostClip) {
            return useRamp ? &rampClip : &hostClip;
        }
        return guid.value == kOtherClip ? &otherClip : nullptr;
    };
};

TEST_F(AnimationHostClipTest, WithNoRequestTheGraphIsLeftAlone) {
    EXPECT_NEAR(Step(), 0.0F, 1e-4F);
    EXPECT_FALSE(graph.hostClip.active);
}

TEST_F(AnimationHostClipTest, ARequestWithNoFadeTakesTheWholePoseAtOnce) {
    Play(kHostClip, 0.0, 0.0F);
    EXPECT_NEAR(Step(), 10.0F, 1e-4F);
    EXPECT_TRUE(graph.hostClip.active);
    EXPECT_FALSE(graph.hostClip.playRequested) << "the tree took the request";
    EXPECT_FLOAT_EQ(graph.hostClip.weight, 1.0F);
}

TEST_F(AnimationHostClipTest, TheFadeMixesTheClipInOverTheGraph) {
    Play(kHostClip, 0.0, 0.4F);
    EXPECT_NEAR(Step(), 0.0F, 1e-4F) << "the step that takes the request has no weight yet";
    EXPECT_NEAR(Step(0.1F), 2.5F, 1e-3F);
    EXPECT_NEAR(Step(0.1F), 5.0F, 1e-3F);
    static_cast<void>(Step(0.2F));
    EXPECT_NEAR(Step(0.1F), 10.0F, 1e-3F);
    EXPECT_FLOAT_EQ(graph.hostClip.weight, 1.0F);
}

TEST_F(AnimationHostClipTest, TheClipStartsWhereTheHostSaidAndRunsOnItsOwnClock) {
    useRamp = true;
    Play(kHostClip, 0.5, 0.0F, 1.0F);
    EXPECT_NEAR(Step(0.1F), 0.5F, 1e-3F) << "the first step does not advance";
    EXPECT_NEAR(Step(0.1F), 0.6F, 1e-3F);
    EXPECT_NEAR(Step(0.1F), 0.7F, 1e-3F);
    EXPECT_NEAR(graph.hostClip.playingTimeSeconds, 0.7, 1e-6);
    Play(kHostClip, 1.5, 0.0F, 2.0F);
    EXPECT_NEAR(Step(0.1F), 1.5F, 1e-3F) << "a seek puts it where the host says, at the new speed";
    EXPECT_NEAR(Step(0.1F), 1.7F, 1e-3F);
}

TEST_F(AnimationHostClipTest, ASeekKeepsTheWeightAndAnotherClipFadesInFromTheGraph) {
    Play(kHostClip, 0.0, 0.0F);
    static_cast<void>(Step());
    Play(kHostClip, 1.0, 5.0F);
    static_cast<void>(Step());
    EXPECT_FLOAT_EQ(graph.hostClip.weight, 1.0F) << "the same clip: a seek, not a new start";
    Play(kOtherClip, 0.0, 1.0F);
    EXPECT_NEAR(Step(0.1F), 0.0F, 1e-4F) << "a new clip fades in from the graph's pose";
    EXPECT_EQ(graph.hostClip.playing.value, kOtherClip);
}

TEST_F(AnimationHostClipTest, ReleasingFadesBackToTheGraphAndClearsTheState) {
    Play(kHostClip, 0.0, 0.0F);
    static_cast<void>(Step());
    graph.hostClip.releaseRequested = true;
    graph.hostClip.releaseSeconds = 0.4F;
    EXPECT_NEAR(Step(0.1F), 7.5F, 1e-3F);
    EXPECT_NEAR(Step(0.1F), 5.0F, 1e-3F);
    static_cast<void>(Step(0.1F));
    EXPECT_NEAR(Step(0.1F), 0.0F, 1e-3F);
    EXPECT_FALSE(graph.hostClip.active);
    EXPECT_EQ(graph.hostClip.playing.value, 0U);
}

TEST_F(AnimationHostClipTest, ReleasingWithNoFadeLetsGoAtOnce) {
    Play(kHostClip, 0.0, 0.0F);
    static_cast<void>(Step());
    graph.hostClip.releaseRequested = true;
    graph.hostClip.releaseSeconds = 0.0F;
    EXPECT_NEAR(Step(), 0.0F, 1e-4F);
    EXPECT_FALSE(graph.hostClip.active);
}

TEST_F(AnimationHostClipTest, ReleasingWhenNothingPlaysIsNothing) {
    graph.hostClip.releaseRequested = true;
    EXPECT_NEAR(Step(), 0.0F, 1e-4F);
    EXPECT_FALSE(graph.hostClip.active);
    EXPECT_FALSE(graph.hostClip.releaseRequested);
}

TEST_F(AnimationHostClipTest, AClipThatIsNotLoadedLeavesTheGraphAndJoinsWhenItIs) {
    Play(99U, 0.0, 0.0F);
    EXPECT_NEAR(Step(), 0.0F, 1e-4F);
    EXPECT_TRUE(graph.hostClip.active) << "the request stands";
    EXPECT_NEAR(Step(), 0.0F, 1e-4F);
}

TEST_F(AnimationHostClipTest, BadNumbersAreTakenAsZero) {
    Play(kHostClip, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN());
    EXPECT_NEAR(Step(), 10.0F, 1e-4F);
    EXPECT_DOUBLE_EQ(graph.hostClip.playingTimeSeconds, 0.0);
    Play(kHostClip, -3.0, 0.0F);
    static_cast<void>(Step(0.0F));
    EXPECT_DOUBLE_EQ(graph.hostClip.playingTimeSeconds, 0.0);
}

TEST_F(AnimationHostClipTest, ANonLoopingClipReportsItsEnd) {
    useRamp = true;
    Play(kHostClip, 1.9, 0.0F, 1.0F, false);
    static_cast<void>(Step(0.0F));
    EXPECT_FALSE(graph.hostClip.atEnd);
    static_cast<void>(Step(0.5F));
    EXPECT_TRUE(graph.hostClip.atEnd);
    EXPECT_NEAR(graph.hostClip.playingTimeSeconds, 2.0, 1e-6) << "it holds its last pose";
}

TEST_F(AnimationHostClipTest, ABareGraphWithNoClipShowsTheHostClip) {
    graph.nodes[1].clip = Asset::AssetGuid{};
    Play(kHostClip, 0.0, 0.0F);
    EXPECT_NEAR(Step(), 10.0F, 1e-4F) << "a character with an empty graph can still be made to play a clip";
}

TEST_F(AnimationHostClipTest, TheHostClipNeverMovesTheObjectWithItsOwnRootMotion) {
    AnimationDriverComponent mixer;
    mixer.rootMotion = AnimationRootMotionMode::ApplyToTarget;
    useRamp = true;
    // Without a host clip the graph's clip (a hold) has no travel; with the ramp as the host clip at full weight the
    // pose is the ramp's but nothing is handed to the object: the host places it.
    Play(kHostClip, 0.0, 0.0F, 1.0F, true);
    for (int i = 0; i < 5; ++i) {
        ASSERT_TRUE(StepSkeletalAnimationGraph(graph, clipFor, 0.1F, skeleton, mixer));
        EXPECT_NEAR(graph.rootMotionDelta.x, 0.0F, 1e-6F) << "step " << i;
        EXPECT_NEAR(graph.rootMotionDelta.z, 0.0F, 1e-6F) << "step " << i;
    }
}

} // namespace
} // namespace AE::Scene
