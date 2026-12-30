// Copyright (c) 2026 Westward Studio. All Rights Reserved.


#include "bone_attachment_pass.h"
#include "aim_offset_3d.h"
#include "animation_socket_3d.h"
#include "animation_clip_asset.h"
#include "animation_graph_component.h"
#include "animation_driver_component.h"

#include <cmath>
#include <vector>

#include <gtest/gtest.h>

#include "event_system.h"
#include "memory_manager.h"
#include "hierarchy_component.h"
#include "process_component.h"
#include "transform_component.h"
#include "world_transform_component.h"
#include "entity_manager.h"
#include "bone_attachment_3d.h"
#include "skeleton_3d.h"
#include "scene_graph.h"
#include "camera_component.h"
#include "mesh_component.h"

namespace AE::Scene::Tests {
namespace {

constexpr float kEpsilon = 1e-4F;

class BoneAttachmentPassTest : public ::testing::Test {
protected:
    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    EntityManager entityManager{memoryManager.GetDefaultAllocator(), eventSystem};
    SceneGraph sceneGraph;

    /// A root at the skeleton's origin and a hand half a metre along its X.
    [[nodiscard]] Entity MakeSkeleton(const Entity parent) {
        const Entity skeleton = entityManager.CreateEntity();
        Skeleton3DComponent component;
        component.skeletonAssetPath = "assets/character.aeskel";
        component.bones = {SkeletonBone{"root", -1, {}, {}, {1.0F, 1.0F, 1.0F}},
                           SkeletonBone{"hand", 0, {0.5F, 0.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};
        entityManager.AddComponent<Skeleton3DComponent>(skeleton, component);
        sceneGraph.AttachTransform(entityManager, skeleton, TransformComponent{});
        if (parent != kInvalidEntity) {
            sceneGraph.SetParent(entityManager, skeleton, parent);
        }
        return skeleton;
    }

    [[nodiscard]] Entity MakeAttachment(const Entity parent, const Entity skeleton,
                                              BoneAttachment3DComponent component) {
        const Entity entity = entityManager.CreateEntity();
        component.skeleton = skeleton;
        entityManager.AddComponent<BoneAttachment3DComponent>(entity, component);
        sceneGraph.AttachTransform(entityManager, entity, TransformComponent{});
        if (parent != kInvalidEntity) {
            sceneGraph.SetParent(entityManager, entity, parent);
        }
        return entity;
    }
};

TEST_F(BoneAttachmentPassTest, SocketRoutesOneClipAcrossTwoRigsWithoutWritingBackToTheGraph) {
    const Entity host = MakeSkeleton(kInvalidEntity);
    const Entity prop = MakeSkeleton(kInvalidEntity);
    const Entity node = entityManager.CreateEntity();
    AnimationSocket3DComponent socket;
    socket.skeleton = host;
    socket.prop = prop;
    socket.hostBone = "hand";
    socket.clip.value = 42;
    socket.loop = false;
    socket.strict = true;
    socket.detachAtEnd = true;
    entityManager.AddComponent<AnimationSocket3DComponent>(node, socket);
    auto& control = entityManager.GetComponent<AnimationSocket3DComponent>(node);
    auto& arms = entityManager.GetComponent<Skeleton3DComponent>(host);
    auto& gun = entityManager.GetComponent<Skeleton3DComponent>(prop);
    Asset::AnimationClipAsset clip;
    clip.durationSeconds = 1.;
    clip.bones.push_back({"hand", {{0., {{.5F, 0.F, 0.F}}}, {1., {{1.5F, 0.F, 0.F}}}}});
    clip.bones.push_back({"bolt", {{0., {{0.F, 0.F, 0.F}}}, {1., {{0.F, 2.F, 0.F}}}}});
    const auto tick = [&](float dt) {
        return SyncBoneAttachment3DObjects(entityManager, sceneGraph, dt,
            [&](Asset::AssetGuid id) { return id.value == 42 ? &clip : nullptr; });
    };
    EXPECT_EQ(tick(0).bound, 0U);
    EXPECT_EQ(control.missingTracks, 2U);
    EXPECT_TRUE(arms.socketPose.empty());
    control.remap = "hand=host:hand;bolt=prop:root";
    EXPECT_EQ(tick(.5F).bound, 1U);
    ASSERT_TRUE(control.bound);
    EXPECT_FLOAT_EQ(GetSkeletonPresentationPose(arms)[1].position.x, 1.F);
    EXPECT_FLOAT_EQ(GetSkeletonPresentationPose(gun)[0].position.y, 1.F);
    EXPECT_FLOAT_EQ(GetSkeletonCurrentPose(arms)[1].position.x, .5F);
    // The prop's bind tag is half a metre from its root. Its animated root stays in the pose.
    const auto& local = entityManager.GetComponent<TransformComponent>(prop);
    EXPECT_NEAR(local.localPosition.x, .5F, kEpsilon);
    EXPECT_NEAR(local.localPosition.y, 0.F, kEpsilon);
    control.autoplay = false;
    control.weight = .5F;
    EXPECT_EQ(tick(.5F).bound, 1U);
    EXPECT_FLOAT_EQ(GetSkeletonPresentationPose(arms)[1].position.x, .75F);
    EXPECT_FLOAT_EQ(GetSkeletonPresentationPose(gun)[0].position.y, .5F);
    control.autoplay = true;
    EXPECT_EQ(tick(.5F).bound, 0U);
    EXPECT_TRUE(arms.socketPose.empty());
    EXPECT_TRUE(gun.socketPose.empty());
}

TEST_F(BoneAttachmentPassTest, SocketRejectsCyclesAndRebindsToAReplacementProp) {
    const Entity host = MakeSkeleton(kInvalidEntity);
    const Entity prop = MakeSkeleton(kInvalidEntity);
    const Entity replacement = MakeSkeleton(kInvalidEntity);
    const Entity node = entityManager.CreateEntity();
    AnimationSocket3DComponent socket;
    socket.skeleton = host;
    socket.prop = prop;
    socket.hostBone = "hand";
    socket.propBone = "root";
    socket.offset.x = .25F;
    entityManager.AddComponent<AnimationSocket3DComponent>(node, socket);
    auto& control = entityManager.GetComponent<AnimationSocket3DComponent>(node);
    EXPECT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph).bound, 1U);
    control.prop = replacement;
    EXPECT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph).bound, 1U);
    EXPECT_FLOAT_EQ(entityManager.GetComponent<TransformComponent>(replacement).localPosition.x, .75F);
    sceneGraph.SetParent(entityManager, host, replacement);
    EXPECT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph).bound, 0U);
    control.prop = host;
    EXPECT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph).bound, 0U);
}

TEST_F(BoneAttachmentPassTest, StationaryYawHoldsFeetThenStepsAndReleasesToLocomotion) {
    const auto rig = MakeSkeleton(kInvalidEntity);
    const auto camera = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, camera, {});
    entityManager.AddComponent<CameraComponent>(camera);
    AimOffset3DComponent aim;
    aim.skeleton = rig;
    aim.camera = camera;
    aim.yawEnabled = true;
    aim.yawSmoothSeconds = 0.F;
    aim.turnThreshold = 45.F;
    aim.turnResidual = 5.F;
    aim.turnSpeed = 100.F;
    aim.stepAngle = 50.F;
    const auto controller = entityManager.CreateEntity();
    entityManager.AddComponent<AimOffset3DComponent>(controller, aim);
    auto& settings = entityManager.GetComponent<AimOffset3DComponent>(controller);
    auto& sk = entityManager.GetComponent<Skeleton3DComponent>(rig);
    sk.bones = {{"pelvis", -1}, {"spine_01", 0}, {"clavicle_r", 1}, {"hand_r", 2},
                {"thigh_l", 0, {.1F, 0.F, 0.F}}, {"thigh_r", 0, {-.1F, 0.F, 0.F}}};
    constexpr float rad = .01745329252F;
    const auto step = [&](float body, float look, float dt, float travel = 0.F) {
        TransformComponent model, view;
        model.localPosition.x = travel;
        EXPECT_TRUE(Math::TryMakeAxisAngle({0, 1, 0}, body * rad, model.localRotation));
        EXPECT_TRUE(Math::TryMakeAxisAngle({0, 1, 0}, look * rad, view.localRotation));
        sceneGraph.SetLocalTransform(entityManager, rig, model);
        sceneGraph.SetLocalTransform(entityManager, camera, view);
        (void)SyncBoneAttachment3DObjects(entityManager, sceneGraph, dt);
    };
    const auto heading = [&](unsigned index) {
        ObjectWorldFrame f;
        EXPECT_TRUE(TryResolvePresentedBoneWorldFrame(sk, index, {}, f));
        const auto v = Math::RotateVector(f.rotation, {0, 0, 1});
        return std::atan2(v.x, v.z) / rad;
    };
    step(0, 0, .01F);
    step(30, 30, .1F); // FPS rotates the root with the view.
    EXPECT_NEAR(heading(0), -30.F, .001F);
    EXPECT_NEAR(heading(3), 0.F, .001F);
    // Two balanced 35-degree pairs replace a 50-degree step and a rushed 20-degree finish.
    step(0, 75, .22F);
    EXPECT_NEAR(heading(0), 17.5F, .001F);
    EXPECT_NEAR(heading(4), 35.F, .001F);
    EXPECT_NEAR(heading(5), 0.F, .001F);
    EXPECT_NEAR(heading(3), 75.F, .001F);
    step(0, 75, .7F);
    EXPECT_NEAR(heading(0), 70.F, .001F);
    step(0, -65, 2.F);
    EXPECT_NEAR(heading(0), -60.F, .001F);
    step(0, -65, .1F, 1.F);
    EXPECT_NEAR(heading(0), 0.F, .001F);
    settings.turnInPlace = false;
    settings.yawRight = 20.F;
    step(0, -65, 1.F, 1.F);
    EXPECT_NEAR(heading(3), -20.F, .001F);
    settings.yawEnabled = false;
    step(0, -65, 1.F);
    EXPECT_NEAR(heading(3), 0.F, .001F);
    EXPECT_FALSE(settings.turn.initialized);
    EXPECT_TRUE(sk.pose.empty());
}

TEST_F(BoneAttachmentPassTest, PlusZModelWrapsYawAndPreservesWeaponElevation) {
    const auto rig = MakeSkeleton(kInvalidEntity);
    const auto camera = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, camera, {});
    entityManager.AddComponent<CameraComponent>(camera);
    AimOffset3DComponent aim;
    aim.skeleton = rig;
    aim.camera = camera;
    aim.yawEnabled = true;
    aim.forwardYaw = 180.F;
    aim.yawSmoothSeconds = .1F;
    aim.smoothSeconds = 0.F;
    const auto controller = entityManager.CreateEntity();
    entityManager.AddComponent<AimOffset3DComponent>(controller, aim);
    auto& sk = entityManager.GetComponent<Skeleton3DComponent>(rig);
    sk.bones = {{"pelvis", -1}, {"spine_01", 0}, {"clavicle_r", 1}, {"hand_r", 2}};
    constexpr float rad = .01745329252F;
    const auto sample = [&](float angle, float dt) {
        TransformComponent view;
        Math::Quaternion yaw, pitch;
        EXPECT_TRUE(Math::TryMakeAxisAngle({0, 1, 0}, angle * rad, yaw));
        EXPECT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, 30.F * rad, pitch));
        view.localRotation = Math::Multiply(yaw, pitch);
        sceneGraph.SetLocalTransform(entityManager, camera, view);
        (void)SyncBoneAttachment3DObjects(entityManager, sceneGraph, dt);
        ObjectWorldFrame f;
        EXPECT_TRUE(TryResolvePresentedBoneWorldFrame(sk, 3, {}, f));
        const auto v = Math::RotateVector(f.rotation, {0, 0, 1});
        EXPECT_NEAR(v.y, .5F, kEpsilon);
        return std::atan2(v.x, v.z) / rad;
    };
    EXPECT_NEAR(sample(170.F, .1F), -10.F, .001F);
    EXPECT_NEAR(sample(-170.F, 0.F), -10.F, .001F);
    EXPECT_NEAR(sample(-170.F, .1F * std::log(2.F)), 0.F, .001F);
    EXPECT_NEAR(sample(-170.F, 2.F), 10.F, .001F);
}

TEST_F(BoneAttachmentPassTest, HybridSamplesOnlyLegsAndCommitsFallbackUntilLanding) {
    const auto rig = MakeSkeleton(kInvalidEntity);
    const auto camera = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, camera, {});
    entityManager.AddComponent<CameraComponent>(camera);
    const auto driver = entityManager.CreateEntity();
    AimOffset3DComponent aim;
    aim.skeleton = rig;
    aim.camera = camera;
    aim.yawEnabled = true;
    aim.yawSmoothSeconds = 0.F;
    aim.turnLeft90.value = 71;
    aim.turnRight90.value = 72;
    entityManager.AddComponent<AimOffset3DComponent>(driver, aim);
    auto& a = entityManager.GetComponent<AimOffset3DComponent>(driver);
    auto& sk = entityManager.GetComponent<Skeleton3DComponent>(rig);
    sk.bones = {{"pelvis", -1}, {"spine_01", 0}, {"clavicle_r", 1}, {"hand_r", 2},
                {"thigh_l", 0}, {"shin_l", 4}, {"thigh_r", 0}, {"shin_r", 6}};
    sk.pose = GetSkeletonCurrentPose(sk);
    ASSERT_TRUE(Math::TryMakeAxisAngle({0, 0, 1}, .2F, sk.pose[3].rotation));
    const auto animated = sk.pose[3].rotation;
    Asset::AnimationClipAsset clip;
    clip.durationSeconds = 1.;
    Asset::AnimationAssetSample mid;
    mid.timeSeconds = .25;
    ASSERT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, .4F, mid.pose.rotation));
    for (const auto* bone : {"shin_l", "shin_r", "hand_r", "pelvis"}) {
        clip.bones.push_back({bone, {{}, mid, {1., {}}}});
    }
    bool rightReady = false;
    const TurnClipResolver resolve = [&](Asset::AssetGuid id) -> const Asset::AnimationClipAsset* {
        return id.value == 71 || (rightReady && id.value == 72) ? &clip : nullptr;
    };
    const auto tick = [&](float degrees, float dt) {
        TransformComponent view;
        EXPECT_TRUE(Math::TryMakeAxisAngle({0, 1, 0}, degrees * .01745329252F, view.localRotation));
        sceneGraph.SetLocalTransform(entityManager, camera, view);
        (void)SyncBoneAttachment3DObjects(entityManager, sceneGraph, dt, resolve);
    };
    tick(90.F, .25F);
    EXPECT_EQ(a.turn.clip.value, 71U);
    EXPECT_NEAR(a.turn.step, 82.F * .01745329252F, .001F);
    const auto shown = GetSkeletonPresentationPose(sk);
    EXPECT_NEAR(shown[5].rotation.x, std::sin(.2F), .001F);
    EXPECT_NEAR(shown[7].rotation.x, 0.F, .001F);
    EXPECT_NEAR(shown[0].rotation.x, 0.F, .001F);
    EXPECT_EQ(sk.pose[3].rotation, animated);
    EXPECT_EQ(sk.pose[5].rotation, Math::Quaternion{});
    tick(90.F, .75F);
    EXPECT_EQ(a.turn.clip.value, 0U);
    tick(-15.F, .05F);
    EXPECT_EQ(a.turn.clip.value, 0U);
    EXPECT_LT(a.turn.step, 0.F);
    EXPECT_GE(a.turn.duration, a.minStepSeconds);
    rightReady = true;
    tick(-15.F, .05F);
    EXPECT_EQ(a.turn.clip.value, 0U);
    EXPECT_EQ(sk.pose[3].rotation, animated);
    a.turn = {};
    a.turnMode = TurnMode::Animation;
    rightReady = false;
    tick(-90.F, .1F);
    EXPECT_FLOAT_EQ(a.turn.step, 0.F);
    a.turnMode = TurnMode::Hybrid;
    a.turnFallback = false;
    tick(-90.F, .1F);
    EXPECT_FLOAT_EQ(a.turn.step, 0.F);
    a.turnMode = TurnMode::Procedural;
    // A PoseDrive external node already playing a registered turn owns the legs.
    AnimationGraphComponent tree;
    tree.nodes[1].externalType = "posedrive.pose_search";
    tree.nodeStates.resize(tree.nodes.size());
    tree.nodeStates[1].externalStarted = true;
    tree.nodeStates[1].externalClip = a.turnLeft90;
    const auto graphEntity = entityManager.CreateEntity();
    AnimationDriverComponent mixer;
    mixer.target = rig;
    entityManager.AddComponent<AnimationDriverComponent>(graphEntity, mixer);
    entityManager.AddComponent<AnimationGraphComponent>(graphEntity, tree);
    tick(90.F, .1F);
    EXPECT_FLOAT_EQ(a.turn.step, 0.F);
    entityManager.GetComponent<AnimationGraphComponent>(graphEntity).nodeStates[1].externalClip = {};
    tick(90.F, .1F);
    EXPECT_GT(a.turn.step, 0.F);
    EXPECT_EQ(a.turn.clip.value, 0U);
}

TEST_F(BoneAttachmentPassTest, ProceduralTurnUsesTheAnimatedStanceAndLeavesTheGraphPoseIntact) {
    const auto rig = MakeSkeleton(kInvalidEntity);
    const auto camera = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, camera, {});
    entityManager.AddComponent<CameraComponent>(camera);
    AimOffset3DComponent aim;
    aim.skeleton = rig;
    aim.camera = camera;
    aim.yawEnabled = true;
    aim.yawSmoothSeconds = 0.F;
    aim.turnMode = TurnMode::Procedural;
    aim.stepAngle = 90.F;
    aim.turnThreshold = 40.F;
    aim.turnResidual = 0.F;
    aim.minStepSeconds = 1.F;
    const auto driver = entityManager.CreateEntity();
    entityManager.AddComponent<AimOffset3DComponent>(driver, aim);
    auto& a = entityManager.GetComponent<AimOffset3DComponent>(driver);
    auto& sk = entityManager.GetComponent<Skeleton3DComponent>(rig);
    sk.bones = {{"pelvis", -1}, {"spine_01", 0}, {"thigh_l", 0}, {"shin_l", 2}, {"foot_l", 3},
                {"thigh_r", 0}, {"shin_r", 5}, {"foot_r", 6}};
    const auto frame = [&](unsigned bone) {
        ObjectWorldFrame f;
        EXPECT_TRUE(TryResolvePresentedBoneWorldFrame(sk, bone, {}, f));
        return f;
    };
    const auto tick = [&](float dt) {
        (void)SyncBoneAttachment3DObjects(entityManager, sceneGraph, dt);
    };
    for (const float direction : {-1.F, 1.F}) {
        TransformComponent view;
        ASSERT_TRUE(Math::TryMakeAxisAngle({0, 1, 0}, direction * 1.2F, view.localRotation));
        sceneGraph.SetLocalTransform(entityManager, camera, view);
        for (const float width : {.04F, .32F}) {
            a.turn = {};
            sk.pose.clear();
            sk.aimOffsets.clear();
            sk.pose = GetSkeletonCurrentPose(sk);
            const bool crouched = width > .1F;
            const float height = crouched ? .68F : .88F;
            sk.pose[0].position = {.03F, height, -.07F};
            for (unsigned hip : {2U, 5U}) {
                const float side = hip == 2U ? -1.F : 1.F;
                const float stagger = crouched ? .16F * side : 0.F;
                sk.pose[hip].position = {.04F * side, 0, 0};
                sk.pose[hip + 1].position = {(width - .04F) * side * .5F, -height * .5F, stagger * .5F - .15F};
                sk.pose[hip + 2].position = {(width - .04F) * side * .5F, -height * .5F, stagger * .5F + .15F};
                ASSERT_TRUE(Math::TryMakeAxisAngle({0, 1, 0}, side * .27F, sk.pose[hip + 2].rotation));
            }
            const unsigned swing = direction > 0.F ? 4U : 7U;
            const unsigned support = swing == 4U ? 7U : 4U;
            const auto start = frame(swing);
            const auto planted = frame(support);
            const auto pivot = frame(0).position;
            tick(.125F);
            tick(.125F);
            EXPECT_LT(Math::Length(frame(support).position - planted.position), kEpsilon);
            EXPECT_NEAR(frame(0).position.y, height, kEpsilon);
            const auto lifted = frame(swing);
            EXPECT_GT(lifted.position.y, start.position.y + .005F);
            tick(0.F);
            EXPECT_LT(Math::Length(lifted.position - frame(swing).position), kEpsilon);
            const auto local = sk.pose[swing].position;
            tick(.25F);
            const auto landed = frame(swing);
            const auto destination = pivot + Math::RotateVector(view.localRotation, start.position - pivot);
            EXPECT_LT(Math::Length(landed.position - destination), kEpsilon);
            const auto desired = Math::Multiply(view.localRotation, start.rotation);
            EXPECT_LT(Math::Length(Math::RotateVector(landed.rotation, {0, 0, 1}) -
                                   Math::RotateVector(desired, {0, 0, 1})), kEpsilon);
            tick(.25F);
            EXPECT_LT(Math::Length(frame(swing).position - destination), kEpsilon);
            tick(.25F);
            EXPECT_LT(Math::Length(frame(support).position - pivot -
                                   Math::RotateVector(view.localRotation, planted.position - pivot)), kEpsilon);
            EXPECT_EQ(sk.pose[swing].position, local);
            EXPECT_FALSE(a.turn.contacts[0].locked);
            EXPECT_FALSE(a.turn.contacts[1].locked);
        }
    }
}

TEST_F(BoneAttachmentPassTest, ImportedStepTransfersItsLiftWithoutAddingAnotherCrouch) {
    const auto rig = MakeSkeleton(kInvalidEntity);
    const auto camera = entityManager.CreateEntity();
    TransformComponent view;
    ASSERT_TRUE(Math::TryMakeAxisAngle({0, 1, 0}, 1.5F, view.localRotation));
    sceneGraph.AttachTransform(entityManager, camera, view);
    entityManager.AddComponent<CameraComponent>(camera);
    AimOffset3DComponent aim;
    aim.skeleton = rig;
    aim.camera = camera;
    aim.yawEnabled = true;
    aim.turnLeft90.value = 1;
    const auto driver = entityManager.CreateEntity();
    entityManager.AddComponent<AimOffset3DComponent>(driver, aim);
    auto& sk = entityManager.GetComponent<Skeleton3DComponent>(rig);
    sk.bones = {{"pelvis", -1}, {"spine_01", 0}, {"thigh_l", 0, {-.12F, 0, 0}},
                {"shin_l", 2, {0, -.45F, 0}}, {"foot_l", 3, {0, -.45F, 0}},
                {"thigh_r", 0, {.12F, 0, 0}}, {"shin_r", 5, {0, -.45F, 0}}, {"foot_r", 6, {0, -.45F, 0}}};
    const auto bend = [](float angle) {
        Math::Quaternion q;
        EXPECT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, angle, q));
        return q;
    };
    Asset::AnimationClipAsset clip;
    clip.durationSeconds = 1.;
    for (unsigned i : {2U, 3U, 4U, 5U, 6U, 7U}) {
        Asset::AnimationAssetSample mid;
        mid.timeSeconds = .25;
        mid.pose.rotation = bend(i == 3U || i == 6U ? -.6F : .3F);
        clip.bones.push_back({sk.bones[i].name, {{}, mid, {1., {}}}});
    }
    const auto tick = [&](float dt) {
        (void)SyncBoneAttachment3DObjects(entityManager, sceneGraph, dt,
            [&](Asset::AssetGuid) { return &clip; });
    };
    const auto foot = [&](unsigned index) {
        ObjectWorldFrame frame;
        EXPECT_TRUE(TryResolvePresentedBoneWorldFrame(sk, index, {}, frame));
        return frame.position;
    };
    sk.pose = GetSkeletonCurrentPose(sk);
    const auto crouch = [&](float angle) {
        sk.pose[0].position.y = .9F * std::cos(angle);
        for (unsigned i : {2U, 5U}) {
            sk.pose[i].rotation = bend(angle);
            sk.pose[i + 1].rotation = bend(-2.F * angle);
            sk.pose[i + 2].rotation = bend(angle);
        }
    };
    crouch(.1F);
    tick(.125F);
    const auto anchor = foot(7);
    crouch(.62F);
    sk.pose[0].position.x += .015F;
    tick(.125F);
    EXPECT_NEAR(foot(4).y, .9F * (1.F - std::cos(.3F)), kEpsilon);
    EXPECT_LT(Math::Length(foot(7) - anchor), kEpsilon);
    tick(.75F);
    EXPECT_NEAR(foot(4).y, 0.F, kEpsilon);
    EXPECT_NEAR(foot(7).y, 0.F, kEpsilon);
}

TEST(AimOffsetValidation, RejectsInvalidTurnSettings) {
    AimOffset3DComponent aim;
    aim.turnResidual = aim.turnThreshold;
    EXPECT_FALSE(IsAimOffset3DValid(aim));
    aim.turnResidual = 0.F;
    aim.turnSpeed = 0.F;
    EXPECT_FALSE(IsAimOffset3DValid(aim));
    aim.turnSpeed = 120.F;
    aim.stepAngle = 0.F;
    EXPECT_FALSE(IsAimOffset3DValid(aim));
}

TEST_F(BoneAttachmentPassTest, AimOffsetLimitsAndSmoothingDriveTheHeldWeapon) {
    const auto rig = MakeSkeleton(kInvalidEntity);
    const auto camera = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, camera, {});
    entityManager.AddComponent<CameraComponent>(camera);
    const auto controller = entityManager.CreateEntity();
    AimOffset3DComponent aim;
    aim.skeleton = rig;
    aim.camera = camera;
    aim.pitchUp = 30.F;
    aim.pitchDown = 45.F;
    aim.shoulderInfluence = 50.F;
    aim.headInfluence = 60.F;
    entityManager.AddComponent<AimOffset3DComponent>(controller, aim);
    BoneAttachment3DComponent attachment;
    attachment.boneName = "hand_r";
    const auto gun = MakeAttachment(kInvalidEntity, rig, attachment);
    auto& settings = entityManager.GetComponent<AimOffset3DComponent>(controller);
    auto& skeleton = entityManager.GetComponent<Skeleton3DComponent>(rig);
    skeleton.bones = {{"spine_01", -1}, {"clavicle_r", 0}, {"hand_r", 1}, {"head", 0}};
    const auto step = [&](float angle, float dt) {
        TransformComponent view;
        EXPECT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, angle, view.localRotation));
        sceneGraph.SetLocalTransform(entityManager, camera, view);
        EXPECT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph, dt).bound, 1U);
        const auto rotation = entityManager.GetComponent<TransformComponent>(gun).localRotation;
        return Math::RotateVector(rotation, {0, 0, -1}).y;
    };
    EXPECT_NEAR(step(1.4F, .016F), .5F, kEpsilon);
    ObjectWorldFrame head;
    ASSERT_TRUE(TryResolvePresentedBoneWorldFrame(skeleton, 3, {}, head));
    EXPECT_NEAR(Math::RotateVector(head.rotation, {0, 0, -1}).y, std::sin(.31415927F), kEpsilon);
    EXPECT_NEAR(step(-1.4F, 0.F), .5F, kEpsilon);
    EXPECT_NEAR(step(-1.4F, aim.smoothSeconds * std::log(2.F)), std::sin(-.1308997F), kEpsilon);
    settings.smoothSeconds = 0.F;
    EXPECT_NEAR(step(-1.4F, .01F), -std::sqrt(.5F), kEpsilon);
    settings.weaponAlignment = false;
    EXPECT_NEAR(step(-1.4F, .01F), std::sin(-.3926991F), kEpsilon);
    settings.enabled = false;
    EXPECT_NEAR(step(1.F, .01F), 0.F, kEpsilon);
    settings.enabled = true;
    settings.neckInfluence = 101.F;
    EXPECT_FALSE(IsAimOffset3DValid(settings));
    EXPECT_NEAR(step(1.F, .01F), 0.F, kEpsilon);
}

TEST_F(BoneAttachmentPassTest, SupportGripOffsetIsAppliedOnlyWithLeftHandIK) {
    const auto rig = MakeSkeleton(kInvalidEntity);
    const auto camera = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, camera, {});
    entityManager.AddComponent<CameraComponent>(camera);
    const auto controller = entityManager.CreateEntity();
    AimOffset3DComponent aim;
    aim.skeleton = rig;
    aim.camera = camera;
    aim.gripOffset = {0.F, .1F, 0.F};
    entityManager.AddComponent<AimOffset3DComponent>(controller, aim);
    auto& skeleton = entityManager.GetComponent<Skeleton3DComponent>(rig);
    skeleton.bones = {{"spine_01", -1}, {"upper_arm_l", 0}, {"forearm_l", 1, {.3F, 0, 0}},
                      {"hand_l", 2, {0, 0, -.3F}}, {"hand_r", 0}};
    for (bool enabled : {true, false, true}) {
        entityManager.GetComponent<AimOffset3DComponent>(controller).leftHandIK = enabled;
        static_cast<void>(SyncBoneAttachment3DObjects(entityManager, sceneGraph, .016F));
        ObjectWorldFrame hand;
        ASSERT_TRUE(TryResolvePresentedBoneWorldFrame(skeleton, 3, {}, hand));
        EXPECT_NEAR(hand.position.y, enabled ? .1F : 0.F, kEpsilon);
        EXPECT_NEAR(std::abs(hand.rotation.w), 1.F, kEpsilon);
        EXPECT_TRUE(skeleton.pose.empty());
    }
}

TEST_F(BoneAttachmentPassTest, HeadCameraDoesNotAccumulatePresentationPitch) {
    const Entity rig = MakeSkeleton(kInvalidEntity);
    BoneAttachment3DComponent anchor;
    anchor.boneName = "Head";
    const Entity mount = MakeAttachment(kInvalidEntity, rig, anchor);
    const Entity camera = entityManager.CreateEntity();
    TransformComponent view;
    ASSERT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, .8F, view.localRotation));
    sceneGraph.AttachTransform(entityManager, camera, view);
    sceneGraph.SetParent(entityManager, camera, mount);
    entityManager.AddComponent<CameraComponent>(camera);
    MeshComponent mesh{}, arms{};
    ASSERT_TRUE(BindFirstPersonMeshes(camera, mesh, arms));
    entityManager.AddComponent<MeshComponent>(rig, mesh);
    auto& skeleton = entityManager.GetComponent<Skeleton3DComponent>(rig);
    skeleton.bones = {{"mixamorig:Spine", -1}, {"mixamorig:Neck", 0}, {"Head", 1}};
    for (int i = 0; i < 10; ++i) {
        sceneGraph.Update(entityManager);
        ASSERT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph).bound, 1U);
        EXPECT_EQ(entityManager.GetComponent<TransformComponent>(mount).localRotation, Math::Quaternion{});
        ObjectWorldFrame head{};
        ASSERT_TRUE(TryResolvePresentedBoneWorldFrame(skeleton, 2, {}, head));
        EXPECT_NEAR(Math::RotateVector(head.rotation, {0, 0, -1}).y, std::sin(.6F), kEpsilon);
    }
}

TEST_F(BoneAttachmentPassTest, BodyPitchMovesWeaponAndBothGripsWithoutFeedingBackIntoAnimation) {
    const Entity body = MakeSkeleton(kInvalidEntity);
    const Entity arms = MakeSkeleton(kInvalidEntity);
    const Entity camera = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, camera, TransformComponent{});
    entityManager.AddComponent<CameraComponent>(camera);
    MeshComponent bodyMesh{}, armsMesh{};
    ASSERT_TRUE(BindFirstPersonMeshes(camera, bodyMesh, armsMesh));
    entityManager.AddComponent<MeshComponent>(body, bodyMesh);
    entityManager.AddComponent<MeshComponent>(arms, armsMesh);
    BoneAttachment3DComponent weapon;
    weapon.boneName = "hand_r";
    const Entity gun = MakeAttachment(kInvalidEntity, body, weapon);
    auto& rig = entityManager.GetComponent<Skeleton3DComponent>(body);
    rig.bones = {{"pelvis", -1}, {"spine_01", 0}, {"spine_02", 1}, {"clavicle_l", 2},
                 {"hand_l", 3, {.12F, 0.F, -.5F}}, {"clavicle_r", 2},
                 {"hand_r", 5, {-.1F, 0.F, -.25F}}, {"neck_01", 2}, {"head", 7}, {"foot_l", 0}};
    rig.pose = GetSkeletonCurrentPose(rig);
    entityManager.GetComponent<Skeleton3DComponent>(arms).bones = rig.bones;
    for (const float pitch : {.9F, .9F, -1.4F, 0.F}) {
        TransformComponent view;
        ASSERT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, pitch, view.localRotation));
        sceneGraph.SetLocalTransform(entityManager, camera, view);
        ASSERT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph).bound, 1U);
        const auto pose = GetSkeletonPresentationPose(rig);
        const auto& held = entityManager.GetComponent<TransformComponent>(gun);
        const auto aim = Math::RotateVector(held.localRotation, {0, 0, -1});
        EXPECT_NEAR(aim.y, std::sin(pitch * .78F), kEpsilon);
        EXPECT_NEAR(held.localPosition.y, .25F * aim.y, kEpsilon);
        ObjectWorldFrame support{}, head{};
        ASSERT_TRUE(TryResolvePresentedBoneWorldFrame(rig, 4, {}, support));
        ASSERT_TRUE(TryResolvePresentedBoneWorldFrame(rig, 8, {}, head));
        EXPECT_NEAR(support.position.y, .5F * aim.y, kEpsilon);
        EXPECT_NEAR(Math::RotateVector(head.rotation, {0, 0, -1}).y, std::sin(.75F * pitch), kEpsilon);
        EXPECT_EQ(pose[9].rotation, Math::Quaternion{});
        EXPECT_EQ(rig.pose[1].rotation, Math::Quaternion{});
        EXPECT_TRUE(entityManager.GetComponent<Skeleton3DComponent>(arms).aimOffsets.empty());
    }
    TransformComponent view;
    ASSERT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, .7F, view.localRotation));
    sceneGraph.SetLocalTransform(entityManager, camera, view);
    rig.ragdollWeight = 1.F;
    static_cast<void>(SyncBoneAttachment3DObjects(entityManager, sceneGraph));
    EXPECT_TRUE(rig.aimOffsets.empty());
    rig.ragdollWeight = 0.F;
    static_cast<void>(SyncBoneAttachment3DObjects(entityManager, sceneGraph));
    EXPECT_FALSE(rig.aimOffsets.empty());
    entityManager.GetComponent<MeshComponent>(body).firstPersonPart = FirstPersonPart::None;
    static_cast<void>(SyncBoneAttachment3DObjects(entityManager, sceneGraph));
    EXPECT_TRUE(rig.aimOffsets.empty());
}

TEST_F(BoneAttachmentPassTest, PutsAnAttachmentOnItsBoneInItsParentsSpace) {
    // Character at x=10, skeleton inside it, attachment sitting 10 cm up the hand bone. The object is
    // a real child of the character, so what the pass writes is the PARENT-RELATIVE transform that
    // the scene graph will compose back onto the bone's world frame - not the world frame itself,
    // which propagation would then move a second time.
    const Entity character = entityManager.CreateEntity();
    TransformComponent characterTransform;
    characterTransform.localPosition = Math::Vector3{10.0F, 0.0F, 0.0F};
    sceneGraph.AttachTransform(entityManager, character, characterTransform);
    const Entity skeleton = MakeSkeleton(character);
    BoneAttachment3DComponent attachment;
    attachment.boneName = "hand";
    attachment.localPosition = Math::Vector3{0.0F, 0.1F, 0.0F};
    const Entity entity = MakeAttachment(character, skeleton, attachment);

    const BoneAttachmentPassReport report = SyncBoneAttachment3DObjects(entityManager, sceneGraph);
    EXPECT_EQ(report.considered, 1U);
    EXPECT_EQ(report.bound, 1U);
    EXPECT_EQ(report.unbound, 0U);

    const BoneAttachment3DComponent& resolved =
        entityManager.GetComponent<BoneAttachment3DComponent>(entity);
    EXPECT_TRUE(resolved.bound);
    EXPECT_EQ(resolved.resolvedBoneIndex, 1U) << "the pass records which bone it actually bound";

    const TransformComponent& local = entityManager.GetComponent<TransformComponent>(entity);
    EXPECT_NEAR(local.localPosition.x, 0.5F, kEpsilon) << "the hand's half metre, relative to the character";
    EXPECT_NEAR(local.localPosition.y, 0.1F, kEpsilon);
    EXPECT_NEAR(local.localPosition.z, 0.0F, kEpsilon);
    EXPECT_TRUE(entityManager.GetComponent<WorldTransformComponent>(entity).dirty)
        << "the world transform is marked for the propagation pass rather than written here";

    sceneGraph.Update(entityManager);
    const Math::Vector3 world = entityManager.GetComponent<WorldTransformComponent>(entity).worldPosition;
    EXPECT_NEAR(world.x, 10.5F, kEpsilon);
    EXPECT_NEAR(world.y, 0.1F, kEpsilon);
    EXPECT_NEAR(world.z, 0.0F, kEpsilon);
}

TEST_F(BoneAttachmentPassTest, FollowsTheRuntimePoseWhenTheSkeletonHasOne) {
    const Entity character = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, character, TransformComponent{});
    const Entity skeleton = MakeSkeleton(character);
    BoneAttachment3DComponent attachment;
    attachment.boneName = "hand";
    const Entity entity = MakeAttachment(character, skeleton, attachment);

    // Something raised the root a metre. The hand's own transform is relative to the ROOT bone, so it
    // goes with it - the pose is read per bone, and the bones the pose does not cover keep their rest
    // transform.
    Skeleton3DComponent& posed = entityManager.GetComponent<Skeleton3DComponent>(skeleton);
    posed.pose = {SkeletonBonePose{{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};

    static_cast<void>(SyncBoneAttachment3DObjects(entityManager, sceneGraph));
    sceneGraph.Update(entityManager);
    const Math::Vector3 world = entityManager.GetComponent<WorldTransformComponent>(entity).worldPosition;
    EXPECT_NEAR(world.x, 0.5F, kEpsilon);
    EXPECT_NEAR(world.y, 1.0F, kEpsilon);
}

TEST_F(BoneAttachmentPassTest, PropagatesTheCurrentBonePoseToAnAttachedChildInTheSamePass) {
    const Entity character = entityManager.CreateEntity();
    TransformComponent characterTransform{};
    characterTransform.localPosition = {10.0F, 0.0F, 0.0F};
    characterTransform.localScale = {2.0F, 2.0F, 2.0F};
    sceneGraph.AttachTransform(entityManager, character, characterTransform);
    const Entity skeleton = MakeSkeleton(character);
    BoneAttachment3DComponent attachment{};
    attachment.boneName = "hand";
    const Entity holder = MakeAttachment(character, skeleton, attachment);
    const Entity prop = entityManager.CreateEntity();
    TransformComponent propOffset{};
    propOffset.localPosition.x = 0.25F;
    sceneGraph.AttachTransform(entityManager, prop, propOffset);
    sceneGraph.SetParent(entityManager, prop, holder);
    sceneGraph.Update(entityManager);

    Math::Quaternion turn{};
    ASSERT_TRUE(Math::TryMakeAxisAngle({0.0F, 0.0F, 1.0F}, 1.5707963F, turn));
    auto& posed = entityManager.GetComponent<Skeleton3DComponent>(skeleton);
    posed.pose = {{{0.0F, 1.0F, 0.0F}, turn, {1.0F, 1.0F, 1.0F}}};

    ASSERT_EQ(SyncBoneAttachment3DObjects(entityManager, sceneGraph).bound, 1U);
    sceneGraph.Update(entityManager);
    const auto& world = entityManager.GetComponent<WorldTransformComponent>(prop);
    EXPECT_NEAR(world.worldPosition.x, 10.0F, kEpsilon);
    EXPECT_NEAR(world.worldPosition.y, 3.5F, kEpsilon);
    EXPECT_NEAR(Math::RotateVector(world.worldRotation, {1.0F, 0.0F, 0.0F}).y, 1.0F, kEpsilon);
}

TEST_F(BoneAttachmentPassTest, ResolvesNestedAttachmentsParentsFirst) {
    // A rifle in the hand, a scope on the rifle. The scope has to be composed from the rifle's
    // transform as this pass wrote it, not from the transform it was authored with - which is why the
    // pass resolves by hierarchy depth rather than in storage order.
    const Entity character = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, character, TransformComponent{});
    const Entity skeleton = MakeSkeleton(character);
    BoneAttachment3DComponent rifleComponent;
    rifleComponent.boneName = "hand";
    const Entity rifle = MakeAttachment(character, skeleton, rifleComponent);
    BoneAttachment3DComponent scopeComponent;
    scopeComponent.boneName = "root";
    scopeComponent.localPosition = Math::Vector3{0.0F, 0.2F, 0.0F};
    const Entity scope = MakeAttachment(rifle, skeleton, scopeComponent);

    const BoneAttachmentPassReport report = SyncBoneAttachment3DObjects(entityManager, sceneGraph);
    EXPECT_EQ(report.bound, 2U);

    // The scope rides the root bone at the character's origin, 20 cm up: relative to the RIFLE, which
    // this pass already put half a metre along +X.
    const TransformComponent& scopeLocal = entityManager.GetComponent<TransformComponent>(scope);
    EXPECT_NEAR(scopeLocal.localPosition.x, -0.5F, kEpsilon);
    EXPECT_NEAR(scopeLocal.localPosition.y, 0.2F, kEpsilon);
    sceneGraph.Update(entityManager);
    const Math::Vector3 scopeWorld = entityManager.GetComponent<WorldTransformComponent>(scope).worldPosition;
    EXPECT_NEAR(scopeWorld.x, 0.0F, kEpsilon);
    EXPECT_NEAR(scopeWorld.y, 0.2F, kEpsilon);
}

TEST_F(BoneAttachmentPassTest, LeavesAnAttachmentAloneWhenItCannotResolveAndSaysSo) {
    const Entity character = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, character, TransformComponent{});
    const Entity skeleton = MakeSkeleton(character);

    // Four unbound reasons, each of which keeps the authored transform: a bone the skeleton does not
    // have, an attachment switched off, a skeleton switched off, and a skeleton reference that names
    // no live entity at all.
    BoneAttachment3DComponent missingBone;
    missingBone.boneName = "tail";
    const Entity tail = MakeAttachment(character, skeleton, missingBone);
    BoneAttachment3DComponent switchedOff;
    switchedOff.boneName = "hand";
    switchedOff.enabled = false;
    const Entity off = MakeAttachment(character, skeleton, switchedOff);
    BoneAttachment3DComponent onDisabledSkeleton;
    onDisabledSkeleton.boneName = "hand";
    const Entity orphan = MakeAttachment(character, skeleton, onDisabledSkeleton);
    BoneAttachment3DComponent dangling;
    dangling.boneName = "hand";
    const Entity danglingEntity = MakeAttachment(character, kInvalidEntity, dangling);

    entityManager.GetComponent<Skeleton3DComponent>(skeleton).enabled = false;
    const BoneAttachmentPassReport report = SyncBoneAttachment3DObjects(entityManager, sceneGraph);
    EXPECT_EQ(report.considered, 4U);
    EXPECT_EQ(report.bound, 0U);
    EXPECT_EQ(report.unbound, 4U);

    for (const Entity entity : {tail, off, orphan, danglingEntity}) {
        const BoneAttachment3DComponent& component =
            entityManager.GetComponent<BoneAttachment3DComponent>(entity);
        EXPECT_FALSE(component.bound);
        EXPECT_EQ(component.resolvedBoneIndex, kInvalidSkeletonBoneIndex);
        const Math::Vector3 position = entityManager.GetComponent<TransformComponent>(entity).localPosition;
        EXPECT_NEAR(position.x, 0.0F, kEpsilon) << "an unresolved attachment keeps what it was authored with";
        EXPECT_NEAR(position.y, 0.0F, kEpsilon);
        EXPECT_NEAR(position.z, 0.0F, kEpsilon);
    }
}

TEST_F(BoneAttachmentPassTest, LetsABoneIndexBeatTheNameWhenItNamesARealBone) {
    const Entity character = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, character, TransformComponent{});
    const Entity skeleton = MakeSkeleton(character);
    BoneAttachment3DComponent component;
    component.boneName = "hand";
    component.boneIndex = 0U; // the root, which wins over the name by the pair's rule
    const Entity entity = MakeAttachment(character, skeleton, component);

    static_cast<void>(SyncBoneAttachment3DObjects(entityManager, sceneGraph));
    EXPECT_EQ(entityManager.GetComponent<BoneAttachment3DComponent>(entity).resolvedBoneIndex, 0U);
    sceneGraph.Update(entityManager);
    const Math::Vector3 world = entityManager.GetComponent<WorldTransformComponent>(entity).worldPosition;
    EXPECT_NEAR(world.x, 0.0F, kEpsilon) << "the root bone is at the skeleton, not half a metre along it";

    // An index that names nothing falls back to the name - that is what makes a re-exported rig with
    // its bones in a different order keep working when the attachment carries both.
    // Read back what is on the entity: the reference lives there, and a locally built component that
    // never had it set would clear the skeleton rather than re-point the bone.
    BoneAttachment3DComponent updated =
        entityManager.GetComponent<BoneAttachment3DComponent>(entity);
    updated.boneIndex = 9U;
    updated.boneName = "hand";
    entityManager.GetComponent<BoneAttachment3DComponent>(entity) = updated;
    static_cast<void>(SyncBoneAttachment3DObjects(entityManager, sceneGraph));
    EXPECT_EQ(entityManager.GetComponent<BoneAttachment3DComponent>(entity).resolvedBoneIndex, 1U);
}

TEST_F(BoneAttachmentPassTest, SkipsAttachmentsThatDoNotTick) {
    const Entity character = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, character, TransformComponent{});
    const Entity skeleton = MakeSkeleton(character);
    BoneAttachment3DComponent component;
    component.boneName = "hand";
    const Entity entity = MakeAttachment(character, skeleton, component);
    ProcessComponent process;
    process.mode = TickMode::Never;
    entityManager.AddComponent<ProcessComponent>(entity, process);
    sceneGraph.Update(entityManager);

    const BoneAttachmentPassReport report = SyncBoneAttachment3DObjects(entityManager, sceneGraph);
    EXPECT_EQ(report.considered, 0U) << "an entity that does not run is not looked at, like every other system";
    EXPECT_FALSE(entityManager.GetComponent<BoneAttachment3DComponent>(entity).bound);

    // Switching it back on resolves it on the very next pass, with no other state to reset.
    entityManager.GetComponent<ProcessComponent>(entity).mode = TickMode::Running;
    sceneGraph.Update(entityManager);
    const BoneAttachmentPassReport again = SyncBoneAttachment3DObjects(entityManager, sceneGraph);
    EXPECT_EQ(again.considered, 1U);
    EXPECT_EQ(again.bound, 1U);
}

TEST_F(BoneAttachmentPassTest, DoesNothingInASceneWithNoAttachments) {
    const Entity character = entityManager.CreateEntity();
    sceneGraph.AttachTransform(entityManager, character, TransformComponent{});
    const BoneAttachmentPassReport report = SyncBoneAttachment3DObjects(entityManager, sceneGraph);
    EXPECT_EQ(report.considered, 0U);
    EXPECT_EQ(report.bound, 0U);
    EXPECT_EQ(report.unbound, 0U);
}

} // namespace
} // namespace AE::Scene::Tests
