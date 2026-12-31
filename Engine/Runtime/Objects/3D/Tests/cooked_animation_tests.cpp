// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "animation_clip_compression.h"
#include "animation_graph.h"
#include "animation_sequencer.h"
#include "ae_file_envelope.h"
#include "asset_resident_size.h"
#include "skeleton_3d.h"
#include "Support/test_scratch.h"

#include <cmath>
#include <gtest/gtest.h>
#include <zlib.h>

namespace AE::Scene {
namespace {
using namespace Asset;

AnimationClipAsset Composite() {
    AnimationClipAsset clip;
    clip.clipId = "timing";
    clip.durationSeconds = 1.0;
    clip.events = {{0, "start"}, {0.215, "plant"}, {0.215, "grip"}, {0.91, "release"}, {1, "end"}};
    for (int i = 0; i < 8; ++i) {
        AnimationAssetBoneTrack track;
        track.bone = "joint_" + std::to_string(i);
        for (double t : {0.0, 0.125, 0.215, 0.215, 0.37, 0.731, 0.91, 1.0}) {
            AnimationAssetSample sample;
            sample.timeSeconds = t;
            const float angle = static_cast<float>(t * i) + static_cast<float>(track.samples.size()) * 0.03F;
            sample.pose.position = {i == 0 ? static_cast<float>(t) : 0.1F, 0.2F, 0.03F};
            sample.pose.rotation = {0, std::sin(angle), 0, std::cos(angle)};
            track.samples.push_back(sample);
        }
        clip.rest.push_back({track.bone, i - 1, track.samples[0].pose.position, {}, {1, 1, 1}});
        clip.bones.push_back(std::move(track));
    }
    clip.samples = clip.bones.front().samples;
    clip.objects.push_back({"prop", clip.bones.back().samples});
    clip.morphWeights.push_back({"mesh", {{0, {0.1F, 0.5F}}, {1, {1.2F, -0.5F}}}});
    return clip;
}

TEST(CookedAnimationTest, RoundTripPreservesEveryChannelAndMetadata) {
    auto clip = Composite();
    clip.conformed = true;
    clip.bones.push_back({"empty", {}});
    std::vector<std::byte> cooked, repeat;
    ASSERT_TRUE(SerializeCookedAnimationClipPayload(clip, cooked));
    ASSERT_TRUE(SerializeCookedAnimationClipPayload(clip, repeat));
    EXPECT_EQ(repeat, cooked);
    const auto s = InspectAnimationClipSummary(cooked);
    ASSERT_TRUE(s.valid && s.hasBones && s.hasRest && s.conformed);
    EXPECT_EQ(s.clipId, clip.clipId);
    EXPECT_EQ(s.boneTrackCount, clip.bones.size());
    EXPECT_EQ(s.morphTrackCount, 1U);
    EXPECT_EQ(s.objectTrackCount, 1U);
    EXPECT_EQ(s.eventCount, clip.events.size());
    AnimationClipAsset loaded;
    ASSERT_TRUE(ParseAnimationClipPayload(cooked, loaded));
    EXPECT_EQ(loaded.clipId, clip.clipId);
    EXPECT_EQ(loaded.durationSeconds, clip.durationSeconds);
    EXPECT_EQ(loaded.conformed, clip.conformed);
    EXPECT_EQ(loaded.events, clip.events);
    EXPECT_EQ(loaded.rest, clip.rest);
    EXPECT_EQ(loaded.samples, clip.samples);
    EXPECT_EQ(loaded.objects, clip.objects);
    EXPECT_EQ(loaded.bones, clip.bones);
    EXPECT_EQ(loaded.morphWeights, clip.morphWeights);
    for (int mode = 0; mode < 2; ++mode) {
        AnimationClipAsset isolated;
        isolated.clipId = "only";
        isolated.durationSeconds = 1;
        if (mode == 0) isolated.objects = clip.objects;
        else isolated.morphWeights = clip.morphWeights;
        ASSERT_TRUE(SerializeCookedAnimationClipPayload(isolated, cooked));
        ASSERT_TRUE(ParseAnimationClipPayload(cooked, loaded));
        EXPECT_EQ(loaded.morphWeights, isolated.morphWeights);
        EXPECT_EQ(loaded.objects, isolated.objects);
        CompressedAnimationClip packed;
        ASSERT_TRUE(CompressAnimationClipAsset(isolated, {}, packed));
        ASSERT_TRUE(TryDecompressAnimationClipAsset(packed, loaded));
        EXPECT_EQ(loaded.morphWeights, isolated.morphWeights);
        EXPECT_EQ(loaded.objects, isolated.objects);
    }
}

TEST(CookedAnimationTest, CorruptionTruncationAndInvalidCountsFailBeforePublication) {
    auto clip = Composite();
    std::vector<std::byte> good;
    ASSERT_TRUE(SerializeCookedAnimationClipPayload(clip, good));
    AnimationClipAsset dest;
    dest.clipId = "retained";
    for (std::size_t size = 0; size < good.size(); ++size) {
        EXPECT_FALSE(ParseCookedAnimationClipPayload({good.begin(), good.begin() + size}, dest));
    }
    auto broken = good;
    broken[broken.size() / 2] ^= std::byte{1};
    EXPECT_FALSE(ParseAnimationClipPayload(broken, dest));
    // Recompute the checksum to exercise the decoder's own count, version, flag, name and finite checks.
    for (const auto at : {4U, 8U, 12U, 20U, 24U, 28U, 32U, 36U, 40U, 44U, 48U, 62U}) {
        broken = good;
        std::fill_n(broken.begin() + at, 4, std::byte{255});
        const auto crc = crc32(0, reinterpret_cast<const Bytef*>(broken.data()), static_cast<uInt>(broken.size() - 4));
        for (unsigned i = 0; i < 4; ++i)
            broken[broken.size() - 4 + i] = static_cast<std::byte>((crc >> (i * 8)) & 255);
        EXPECT_FALSE(ParseAnimationClipPayload(broken, dest)) << at;
    }
    EXPECT_EQ(dest.clipId, "retained");
    clip.bones[0].samples.back().timeSeconds = -1;
    EXPECT_FALSE(SerializeCookedAnimationClipPayload(clip, broken));
}

void SamePose(const Skeleton3DComponent& a, const Skeleton3DComponent& b) {
    ASSERT_EQ(a.pose.size(), a.bones.size());
    ASSERT_EQ(b.pose.size(), a.pose.size());
    for (std::uint32_t i = 0; i < a.pose.size(); ++i) {
        EXPECT_EQ(a.pose[i].position, b.pose[i].position);
        EXPECT_EQ(a.pose[i].rotation, b.pose[i].rotation);
        EXPECT_EQ(a.pose[i].scale, b.pose[i].scale);
        ObjectWorldFrame wa, wb;
        ASSERT_TRUE(TryResolveSkeletonBoneWorldFrame(a, i, {}, wa));
        ASSERT_TRUE(TryResolveSkeletonBoneWorldFrame(b, i, {}, wb));
        EXPECT_EQ(wa.position, wb.position);
        EXPECT_EQ(wa.rotation, wb.rotation);
        EXPECT_EQ(wa.scale, wb.scale);
    }
}

TEST(CookedAnimationTest, GraphAndSequencerMatchAtContactsSeeksLoopsAndBlends) {
    const auto file = ::AE::Tests::ScratchPath("mixed.acast");
    ASSERT_TRUE(SaveAnimationClipAsset(Composite(), file));
    AnimationClipAsset source, loaded;
    ASSERT_TRUE(LoadAnimationClipAsset(file, source));
    std::vector<std::byte> cooked;
    ASSERT_TRUE(SerializeCookedAnimationClipPayload(source, cooked));
    ASSERT_TRUE(WriteAeFile(file, AssetKind::Animation, cooked));
    ASSERT_TRUE(LoadAnimationClipForPlayback(file, loaded));
    ASSERT_TRUE(IsAnimationClipAssetValid(loaded));
    EXPECT_EQ(loaded.bones[0].samples.size(), 8U);
    EXPECT_EQ(loaded.bones[1].rotationKeys.size(), 8U);
    EXPECT_LT(AssetResidentBytes(loaded), AssetResidentBytes(source));
    std::vector<std::byte> again;
    ASSERT_TRUE(SerializeCookedAnimationClipPayload(loaded, again));
    EXPECT_EQ(again, cooked);
    Skeleton3DComponent a;
    for (const auto& bone : source.rest)
        a.bones.push_back({bone.bone, bone.parent, bone.position, bone.rotation, bone.scale});
    auto b = a;
    for (double t : {0.215, 0.125, 0.99999, 0.0, 0.91, 1.0, 0.215000001, 0.214999999}) {
        ASSERT_TRUE(PoseSkeletonAtTime(source, t, a));
        ASSERT_TRUE(PoseSkeletonAtTime(loaded, t, b));
        SamePose(a, b);
    }
    AnimationDriverComponent driver;
    driver.rootMotion = AnimationRootMotionMode::ApplyToTarget;
    for (auto mode : {AnimationTransitionMode::Inertialize, AnimationTransitionMode::Crossfade}) {
        driver.transition = mode;
        AnimationSequencerComponent x;
        x.isPlaying = true;
        x.blendInSeconds = 0.21F;
        auto y = x;
        int contacts = 0;
        for (int i = 0; i < 240; ++i) {
            if (i == 120) x.speed = y.speed = -1;
            ASSERT_TRUE(StepSkeletalAnimationSequencer(x, source, 1.F / 60, a, driver));
            ASSERT_TRUE(StepSkeletalAnimationSequencer(y, loaded, 1.F / 60, b, driver));
            SamePose(a, b);
            EXPECT_EQ(x.rootMotionDelta, y.rootMotionDelta);
            EXPECT_EQ(x.firedEvents, y.firedEvents);
            for (const auto& event : x.firedEvents) if (event == "plant") ++contacts;
        }
        EXPECT_GT(contacts, 1);
    }
    AnimationGraphComponent x;
    x.nodes[1].clip = AssetGuid{42};
    auto y = x;
    for (int i = 0; i < 130; ++i) {
        ASSERT_TRUE(StepSkeletalAnimationGraph(x, [&](AssetGuid) { return &source; }, 1.F / 60, a, driver));
        ASSERT_TRUE(StepSkeletalAnimationGraph(y, [&](AssetGuid) { return &loaded; }, 1.F / 60, b, driver));
        SamePose(a, b);
        EXPECT_EQ(x.firedEvents, y.firedEvents);
        EXPECT_EQ(x.rootMotionDelta, y.rootMotionDelta);
    }
}
} // namespace
} // namespace AE::Scene
