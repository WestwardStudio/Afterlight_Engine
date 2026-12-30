// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

#include "retarget_test_rig.h"
#include "retarget_conform.h"
#include "retarget_files.h"
#include "retarget_playback.h"
#include "skeleton_asset.h"
#include "Support/test_scratch.h"

namespace AE::Retarget {
namespace {
using namespace TestRig;

TEST(FullRigTest, RigidIslandsStayOnTheirJointWhileConnectedSkinCanBlend) {
    TPoseRig rig;
    const auto& ref = GetHumanoidReference();
    ConformOptions options;
    options.fullRig = true;
    const auto layout = ConformSkeleton(rig.skeleton, MatchHumanoid(rig.skeleton, ref), ref, nullptr, options);
    ASSERT_TRUE(layout);
    auto mesh = MakeMesh(rig);
    const auto arm = mesh.skinningInfluences.front().joints[0];
    const auto elbow = FindBone(rig.skeleton, "LeftForeArm");
    ASSERT_GE(elbow, 0);
    // Two disconnected patches occupy identical positions. Only the second
    // has a blend, on the triangle furthest from the first vertex.
    const auto vertex = mesh.vertices.front();
    const auto influence = mesh.skinningInfluences.front();
    mesh.vertices.resize(8, vertex);
    mesh.skinningInfluences.resize(8, influence);
    for (std::size_t i = 0; i < 8; ++i) {
        if (i % 2) mesh.vertices[i].position.x += .01F;
        if (i % 4 >= 2) mesh.vertices[i].position.y += .01F;
    }
    mesh.indices = {0, 1, 2, 2, 1, 3, 4, 5, 6, 6, 5, 7};
    auto& blend = mesh.skinningInfluences[7];
    blend.weights[0] = .8F;
    blend.weights[1] = .2F;
    blend.joints[1] = static_cast<std::uint32_t>(elbow);
    ASSERT_TRUE(ConformMesh(mesh, *layout, nullptr, SkinBlend::DualQuaternion, ConformMeshMode::KeepRestPose));
    ASSERT_TRUE(Asset::IsMeshSkinningDataValid(mesh));
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& skin = mesh.skinningInfluences[i];
        EXPECT_EQ(skin.joints[0], static_cast<std::uint32_t>(layout->boneOfRigBone[arm]));
        EXPECT_FLOAT_EQ(skin.weights[0], 1.F);
    }
    EXPECT_LT(mesh.skinningInfluences[4].weights[0], 1.F);
}

TEST(FullRigTest, MixamoMeshSkeletonAndBakedTracksAgree) {
    TPoseRig rig;
    const auto append = [&](const std::string& name, const std::string& parent) {
        if (FindBone(rig.skeleton, name) >= 0) return;
        RetargetBone bone;
        bone.name = name;
        bone.parent = FindBone(rig.skeleton, parent);
        ASSERT_GE(bone.parent, 0);
        auto frame = rig.world[bone.parent];
        frame.position.x += name.starts_with("Left") ? .025F : -.025F;
        rig.skeleton.bones.push_back(bone);
        rig.world.push_back(frame);
    };
    for (const std::string side : {"Left", "Right"}) {
        append(side + "Toe_End", side + "ToeBase");
        for (const auto finger : {"Thumb", "Index", "Middle", "Ring", "Pinky"}) {
            auto parent = side + "Hand";
            for (int i = 1; i <= 4; ++i) {
                auto name = side + "Hand" + finger + std::to_string(i);
                append(name, parent);
                parent = name;
            }
        }
    }
    rig.skeleton = SkeletonFromWorld(rig.skeleton, rig.world);
    auto mesh = MakeMesh(rig);
    auto clip = MakeClip(rig, "exercise");
    ASSERT_EQ(mesh.joints.size(), 65U);
    for (std::size_t i = 0; i < mesh.joints.size(); ++i) {
        auto& name = rig.skeleton.bones[i].name;
        name = "mixamorig:" + name;
        mesh.joints[i].name = clip.rest[i].bone = clip.bones[i].bone = name;
        for (auto& sample : clip.bones[i].samples) {
            const auto axis = Math::Normalize(Vector3{.31F, .57F, .83F});
            sample.pose.rotation = Math::Multiply(sample.pose.rotation, AxisAngle(axis, .43F * static_cast<float>(sample.timeSeconds)));
        }
    }
    EXPECT_EQ(std::ranges::count(MixamoEndSites(rig.skeleton), true), 13);
    const auto& ref = GetHumanoidReference();
    ConformOptions options;
    options.fullRig = true;
    const auto layout = ConformSkeleton(rig.skeleton, MatchHumanoid(rig.skeleton, ref), ref, nullptr, options);
    ASSERT_TRUE(layout);
    ASSERT_EQ(layout->skeleton.bones.size(), 187U);
    const auto bind = ComputeWorldTransforms(layout->restSkeleton);
    // Probe every helper at its fitted origin with a vertex on its source limb.
    for (std::size_t i = 0; i < ref.info.size(); ++i) {
        if (ref.info[i].kind != HumanoidBoneKind::Corrective && ref.info[i].kind != HumanoidBoneKind::Twist) continue;
        auto carrier = ref.skeleton.bones[i].parent;
        while (carrier >= 0 && layout->added[carrier]) carrier = ref.skeleton.bones[carrier].parent;
        ASSERT_GE(carrier, 0);
        const auto it = std::ranges::find(layout->boneOfRigBone, carrier);
        ASSERT_NE(it, layout->boneOfRigBone.end());
        auto vertex = mesh.vertices.front();
        vertex.position = bind[i].position;
        mesh.vertices.push_back(vertex);
        auto skin = mesh.skinningInfluences.front();
        skin.joints[0] = static_cast<std::uint32_t>(it - layout->boneOfRigBone.begin());
        mesh.skinningInfluences.push_back(skin);
    }
    auto& packed = mesh.skinningInfluences.front();
    packed.joints[1] = 7U;
    packed.joints[2] = 9U;
    packed.joints[3] = 10U;
    packed.weights[0] = .9F;
    packed.weights[1] = .05F;
    packed.weights[2] = .04F;
    packed.weights[3] = .01F;
    const auto dir = Tests::MakeTestCaseDirectory();
    RetargetFilesRequest request;
    request.model = dir / "mix.asset";
    request.animations = {dir / "exercise.acast"};
    request.backupRoot = dir / ".backup";
    ASSERT_TRUE(Asset::SaveMeshAsset(mesh, request.model));
    ASSERT_TRUE(Asset::SaveAnimationClipAsset(clip, request.animations.front()));
    const auto result = RetargetFiles(request, ref);
    ASSERT_TRUE(result.ok) << result.error;
    Asset::SkeletonAsset skeleton;
    Asset::MeshAsset output;
    ASSERT_TRUE(Asset::LoadSkeletonAsset(dir / "mix.arig", skeleton));
    ASSERT_TRUE(Asset::LoadMeshAsset(request.model, output));
    ASSERT_TRUE(Asset::IsMeshSkinningDataValid(output));
    ASSERT_TRUE(Asset::LoadAnimationClipAsset(request.animations.front(), clip));
    ASSERT_EQ(skeleton.joints.size(), 187U);
    ASSERT_EQ(output.joints.size(), 187U);
    ASSERT_EQ(clip.bones.size(), 187U);
    ASSERT_EQ(output.vertices.size(), mesh.vertices.size());
    std::vector<bool> weighted(187);
    for (std::size_t v = 0; v < output.vertices.size(); ++v) {
        EXPECT_EQ(Math::LengthSquared(output.vertices[v].position - mesh.vertices[v].position), 0.F);
        const auto& skin = output.skinningInfluences[v];
        float total = 0.F;
        for (std::size_t j = 0; j < Asset::kMaxJointInfluences; ++j) {
            if (!skin.weights[j]) continue;
            ASSERT_LT(skin.joints[j], 187U);
            weighted[skin.joints[j]] = true;
            total += skin.weights[j];
            EXPECT_NE(ref.info[skin.joints[j]].kind, HumanoidBoneKind::Socket);
            EXPECT_NE(ref.info[skin.joints[j]].kind, HumanoidBoneKind::IK);
        }
        EXPECT_NEAR(total, 1.F, 1e-5F);
    }
    EXPECT_LT(output.skinningInfluences.front().weights[0], .9F);
    for (std::size_t i = 0; i < 187; ++i) {
        const auto& track = clip.bones[i];
        SCOPED_TRACE(track.bone);
        EXPECT_EQ(track.bone, ref.skeleton.bones[i].name);
        EXPECT_EQ(output.joints[i].name, track.bone);
        EXPECT_EQ(skeleton.joints[i].name, track.bone);
        const auto kind = ref.info[i].kind;
        if (track.bone.starts_with("elbow_pole_") || track.bone.starts_with("knee_pole_") ||
            track.bone.starts_with("hand_ik_") || track.bone.starts_with("foot_ik_") || track.bone == "pelvis_ik") {
            EXPECT_TRUE(ConformedPlayback::DrivesTranslation(track.bone));
            ASSERT_FALSE(track.samples.empty());
            EXPECT_GT(Math::LengthSquared(track.samples.back().pose.position - track.samples.front().pose.position), .0001F);
        }
        if (kind != HumanoidBoneKind::Corrective && kind != HumanoidBoneKind::Twist) continue;
        EXPECT_TRUE(weighted[i]);
        ASSERT_FALSE(track.samples.empty());
        const auto a = track.samples.front().pose.rotation, b = track.samples.back().pose.rotation;
        EXPECT_LT(std::abs(a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w), .999999F);
    }
}
} // namespace
} // namespace AE::Retarget
