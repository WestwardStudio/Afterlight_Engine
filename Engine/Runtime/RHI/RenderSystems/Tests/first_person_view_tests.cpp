// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include <gtest/gtest.h>
#include "first_person_view.h"
#include "camera_component.h"

namespace AE::Render {
TEST(FirstPersonViewTest, OwnerAndOtherViewsKeepIndependentBodyAndShadowChoices) {
    Scene::MeshComponent mesh{};
    const Scene::Entity owner{7, 2}, other{7, 3};
    EXPECT_EQ(ResolveFirstPersonDraw(mesh, owner), FirstPersonDraw::Full);
    mesh.firstPersonCamera = owner;
    mesh.firstPersonPart = Scene::FirstPersonPart::Body;
    EXPECT_EQ(ResolveFirstPersonDraw(mesh, owner), FirstPersonDraw::Legs);
    EXPECT_EQ(ResolveFirstPersonDraw(mesh, other), FirstPersonDraw::Full);
    EXPECT_EQ(ResolveFirstPersonDraw(mesh, Scene::kInvalidEntity), FirstPersonDraw::Full);
    EXPECT_TRUE(FirstPersonCastsShadow(mesh));
    mesh.firstPersonPart = Scene::FirstPersonPart::Arms;
    EXPECT_EQ(ResolveFirstPersonDraw(mesh, owner), FirstPersonDraw::Arms);
    EXPECT_EQ(ResolveFirstPersonDraw(mesh, other), FirstPersonDraw::Hidden);
    EXPECT_EQ(ResolveFirstPersonDraw(mesh, Scene::kInvalidEntity), FirstPersonDraw::Hidden);
    EXPECT_FALSE(FirstPersonCastsShadow(mesh));
}

TEST(FirstPersonViewTest, BindingIsReversibleAndRejectsAliasing) {
    Scene::MeshComponent body{}, arms{};
    const Scene::Entity owner{2, 1};
    EXPECT_FALSE(Scene::BindFirstPersonMeshes(owner, body, body));
    ASSERT_TRUE(Scene::BindFirstPersonMeshes(owner, body, arms));
    EXPECT_EQ(ResolveFirstPersonDraw(body, owner), FirstPersonDraw::Legs);
    EXPECT_EQ(ResolveFirstPersonDraw(arms, owner), FirstPersonDraw::Arms);
    ASSERT_TRUE(Scene::BindFirstPersonMeshes(Scene::kInvalidEntity, body, arms));
    EXPECT_EQ(ResolveFirstPersonDraw(body, owner), FirstPersonDraw::Full);
    EXPECT_EQ(arms.firstPersonPart, Scene::FirstPersonPart::None);
}

TEST(FirstPersonViewTest, PreservesMaterialRangesAndRejectsChestTriangles) {
    Asset::MeshAsset mesh;
    mesh.joints.resize(4);
    mesh.joints[0].name = "pelvis";
    mesh.joints[1].name = "thigh_l";
    mesh.joints[2].parentIndex = 1;
    mesh.joints[3].name = "mixamorig:RightUpLeg";
    mesh.vertices.resize(6);
    mesh.skinningInfluences.resize(6);
    for (unsigned i = 0; i < 6; ++i) {
        mesh.skinningInfluences[i].joints[0] = i % 4;
        mesh.skinningInfluences[i].weights[0] = 1.F;
    }
    mesh.indices = {0, 1, 2, 1, 2, 3, 2, 3, 5};
    mesh.surfaces = {{0, 3, 0}, {3, 6, 1}};
    const auto legs = BuildFirstPersonLegs(mesh);
    EXPECT_EQ(legs.indices, (std::vector<std::uint32_t>{1, 2, 3, 2, 3, 5}));
    EXPECT_EQ(legs.surfaces, (std::vector<Asset::MeshSurface>{{0, 0, 0}, {0, 6, 1}}));
    EXPECT_EQ(mesh.indices.size(), 9U);
    mesh.indices.back() = 99;
    EXPECT_TRUE(BuildFirstPersonLegs(mesh).indices.empty());
}

TEST(FirstPersonViewTest, PitchKeepsReferenceTagOnCamera) {
    const auto tag = Math::Matrix4x4::ComposeTrs({.1F, .4F, -.2F}, {}, {1, 1, 1});
    Math::Matrix4x4 inverse;
    ASSERT_TRUE(Math::TryInverse(tag, inverse));
    for (float pitch : {0.F, -.8F, -1.48F, .75F}) {
        Math::Quaternion rotation;
        ASSERT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, pitch, rotation));
        const auto camera = Math::Matrix4x4::ComposeTrs({1, 1.7F, 2}, rotation, {1, 1, 1});
        const auto actual = FirstPersonArmWorld(camera, inverse) * tag;
        for (const auto p : {Math::Vector3{}, Math::Vector3{0, 0, -1}})
            EXPECT_LT(Math::Length(Math::TransformPoint(actual, p) - Math::TransformPoint(camera, p)), 1e-5F);
    }
}

TEST(FirstPersonViewTest, CameraDefaultsAndImportedSocketBasis) {
    const Scene::CameraComponent camera{};
    EXPECT_FLOAT_EQ(camera.fieldOfViewDegrees, 60.F);
    EXPECT_FLOAT_EQ(camera.nearPlane, .001F);
    EXPECT_TRUE(Scene::IsCameraComponentValid(camera));
    auto tag = Math::Matrix4x4::Identity();
    tag.m[0][0] = -1.F;
    tag.m[1][1] = tag.m[2][2] = 0.F;
    tag.m[1][2] = tag.m[2][1] = 1.F;
    const auto world = FirstPersonArmWorld(Math::Matrix4x4::Identity(), tag);
    EXPECT_FLOAT_EQ(Math::TransformPoint(world, {0, 0, 1}).z, -1.F);
    EXPECT_FLOAT_EQ(Math::TransformPoint(world, {0, 1, 0}).y, 1.F);
}

TEST(FirstPersonViewTest, PitchClearsVestWithoutMovingGroundContact) {
    float previous = 0.F;
    for (float degrees : {-20.F, 0.F, 30.F, 47.5F, 65.F, 88.F}) {
        Math::Quaternion rotation;
        ASSERT_TRUE(Math::TryMakeAxisAngle({1, 0, 0}, -degrees * std::numbers::pi_v<float> / 180.F, rotation));
        const auto body = OwnerBodyTransform(rotation, -.1F);
        EXPECT_NEAR(Math::TransformPoint(body, {.2F, -.1F, .1F}).z, .1F, 1e-6F);
        const auto offset = Math::TransformPoint(body, {0, .9F, 0}).z;
        EXPECT_LE(offset, previous + 1e-6F);
        if (degrees <= 30.F) EXPECT_NEAR(offset, -.115F, 1e-6F);
        if (degrees >= 65.F) EXPECT_NEAR(offset, -.355F, 1e-6F);
        previous = offset;
    }
}

TEST(FirstPersonViewTest, OwnerKeepsVestAndBeltWithoutHeadOrDuplicateArms) {
    Asset::MeshAsset mesh;
    for (auto name : {"pelvis", "spine_01", "vest", "neck_01", "clavicle_l", "hand_l"}) {
        mesh.joints.emplace_back().name = name;
    }
    mesh.joints[1].parentIndex = 0;
    for (unsigned i = 2; i <= 4; ++i) mesh.joints[i].parentIndex = 1;
    mesh.joints[5].parentIndex = 4;
    mesh.vertices.resize(6);
    mesh.skinningInfluences.resize(6);
    for (unsigned i = 0; i < 6; ++i) {
        mesh.skinningInfluences[i].joints[0] = i;
        mesh.skinningInfluences[i].weights[0] = 1.F;
    }
    mesh.indices = {0, 1, 2, 1, 2, 3, 1, 4, 5};
    EXPECT_EQ(BuildFirstPersonLegs(mesh, true).indices, (std::vector<std::uint32_t>{0, 1, 2}));
    EXPECT_EQ(mesh.indices.size(), 9U);
}
} // namespace AE::Render
