// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include <gtest/gtest.h>
#include "first_person_view.h"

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
} // namespace AE::Render
