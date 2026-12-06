// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "collider_fit.h"

#include <cmath>

#include <gtest/gtest.h>

namespace AE::Scene::Tests {
namespace {

Asset::MeshAsset MakeBox(const Math::Vector3 min, const Math::Vector3 max) {
    Asset::MeshAsset mesh;
    for (int i = 0; i < 8; ++i) {
        Asset::MeshVertex v{};
        v.position = {(i & 1) ? max.x : min.x, (i & 2) ? max.y : min.y, (i & 4) ? max.z : min.z};
        mesh.vertices.push_back(v);
    }
    mesh.indices = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
    return mesh;
}

/// A square grid of `cells` x `cells` quads, `size` metres across and centred (or shifted by `offsetX`),
/// each vertex raised by `heightAt(x, z)`.
template <typename F>
Asset::MeshAsset MakeGrid(const int cells, const float size, const float offsetX, F heightAt) {
    Asset::MeshAsset mesh;
    for (int row = 0; row <= cells; ++row) {
        for (int col = 0; col <= cells; ++col) {
            Asset::MeshVertex v{};
            const float x = (static_cast<float>(col) / static_cast<float>(cells) - 0.5F) * size;
            const float z = (static_cast<float>(row) / static_cast<float>(cells) - 0.5F) * size;
            v.position = {x + offsetX, heightAt(x, z), z};
            mesh.vertices.push_back(v);
        }
    }
    const int stride = cells + 1;
    for (int row = 0; row < cells; ++row) {
        for (int col = 0; col < cells; ++col) {
            const auto i0 = static_cast<std::uint32_t>(row * stride + col);
            const auto i1 = i0 + 1U;
            const auto i2 = i0 + static_cast<std::uint32_t>(stride);
            const auto i3 = i2 + 1U;
            mesh.indices.insert(mesh.indices.end(), {i0, i2, i1, i1, i2, i3});
        }
    }
    return mesh;
}

TEST(ColliderFitTest, ACubeIsABoxOfItsExtents) {
    ColliderComponent collider{};
    collider.collisionLayer = 4U;
    collider.friction = 0.7F;
    const ColliderFitResult r = FitColliderToMesh(MakeBox({-1.0F, -2.0F, -3.0F}, {1.0F, 2.0F, 3.0F}), ColliderFitMode::Auto, collider);
    ASSERT_TRUE(r.fitted);
    EXPECT_EQ(r.mode, ColliderFitMode::Box);
    EXPECT_EQ(collider.shapeType, ColliderShapeType::Box);
    EXPECT_NEAR(collider.halfExtents.x, 1.0F, 1e-5F);
    EXPECT_NEAR(collider.halfExtents.y, 2.0F, 1e-5F);
    EXPECT_NEAR(collider.halfExtents.z, 3.0F, 1e-5F);
    EXPECT_EQ(collider.collisionLayer, 4U) << "the author's settings stay";
    EXPECT_FLOAT_EQ(collider.friction, 0.7F);
}

TEST(ColliderFitTest, AnOffCentreBoxBecomesAShiftedChildSoItStillLinesUp) {
    ColliderComponent collider{};
    const ColliderFitResult r = FitColliderToMesh(MakeBox({2.0F, 0.0F, -1.0F}, {4.0F, 1.0F, 1.0F}), ColliderFitMode::Box, collider);
    ASSERT_TRUE(r.fitted);
    ASSERT_EQ(collider.shapeType, ColliderShapeType::Compound);
    ASSERT_EQ(collider.compoundChildren.size(), 1U);
    EXPECT_NEAR(collider.compoundChildren[0].localPosition.x, 3.0F, 1e-5F);
    EXPECT_NEAR(collider.compoundChildren[0].localPosition.y, 0.5F, 1e-5F);
}

TEST(ColliderFitTest, AFlatPlaneGetsThicknessDownwardsSoItsTopStaysPut) {
    ColliderComponent collider{};
    const ColliderFitResult r = FitColliderToMesh(MakeGrid(1, 20.0F, 0.0F, [](float, float) { return 0.0F; }), ColliderFitMode::Auto, collider);
    ASSERT_TRUE(r.fitted);
    EXPECT_EQ(r.mode, ColliderFitMode::Box);
    ASSERT_EQ(collider.shapeType, ColliderShapeType::Compound);
    const CompoundChildCollider& child = collider.compoundChildren[0];
    EXPECT_NEAR(child.localPosition.y + child.halfExtents.y, 0.0F, 1e-5F) << "the top face is the plane";
    EXPECT_GE(child.halfExtents.y, 0.05F);
    EXPECT_NEAR(child.halfExtents.x, 10.0F, 1e-4F);
}

TEST(ColliderFitTest, AHillyFloorBecomesASurfaceThatFollowsItsTop) {
    const auto hill = [](const float x, const float z) { return 2.0F * std::exp(-(x * x + z * z) / 20.0F); };
    const Asset::MeshAsset mesh = MakeGrid(40, 20.0F, 0.0F, hill);
    ColliderComponent collider{};
    const ColliderFitResult r = FitColliderToMesh(mesh, ColliderFitMode::Auto, collider);
    ASSERT_TRUE(r.fitted);
    EXPECT_EQ(r.mode, ColliderFitMode::Surface);
    ASSERT_EQ(collider.shapeType, ColliderShapeType::Heightfield);
    const HeightfieldColliderData& hf = collider.heightfield;
    ASSERT_GE(hf.columns, 17U);
    const float halfCols = 0.5F * static_cast<float>(hf.columns - 1U);
    for (std::uint32_t row = 0U; row < hf.rows; row += 3U) {
        for (std::uint32_t col = 0U; col < hf.columns; col += 3U) {
            const float x = (static_cast<float>(col) - halfCols) * hf.cellSizeX;
            const float z = (static_cast<float>(row) - 0.5F * static_cast<float>(hf.rows - 1U)) * hf.cellSizeZ;
            EXPECT_NEAR(hf.heights[static_cast<std::size_t>(row) * hf.columns + col], hill(x, z), 0.12F) << x << "," << z;
        }
    }
}

TEST(ColliderFitTest, ASurfaceAskedForOnAnOffCentreMeshSaysSoAndAutoUsesAHull) {
    const Asset::MeshAsset mesh = MakeGrid(10, 10.0F, 30.0F, [](const float x, const float) { return 0.3F * x; });
    ColliderComponent collider{};
    const ColliderFitResult asked = FitColliderToMesh(mesh, ColliderFitMode::Surface, collider);
    EXPECT_FALSE(asked.fitted);
    EXPECT_FALSE(asked.note.empty());
    EXPECT_EQ(collider.shapeType, ColliderShapeType::Box) << "a refused fit changes nothing";
    const ColliderFitResult autoFit = FitColliderToMesh(mesh, ColliderFitMode::Auto, collider);
    ASSERT_TRUE(autoFit.fitted);
    EXPECT_EQ(autoFit.mode, ColliderFitMode::ConvexHull);
}

TEST(ColliderFitTest, ADenseRoundMeshGivesABoundedHullThatReachesItsExtremes) {
    Asset::MeshAsset mesh;
    for (int lat = 1; lat < 60; ++lat) {
        for (int lon = 0; lon < 120; ++lon) {
            const float theta = 3.14159265F * static_cast<float>(lat) / 60.0F;
            const float phi = 6.2831853F * static_cast<float>(lon) / 120.0F;
            Asset::MeshVertex v{};
            v.position = {3.0F * std::sin(theta) * std::cos(phi), 3.0F * std::cos(theta), 3.0F * std::sin(theta) * std::sin(phi)};
            mesh.vertices.push_back(v);
        }
    }
    for (std::uint32_t i = 0U; i + 2U < mesh.vertices.size(); ++i) {
        mesh.indices.insert(mesh.indices.end(), {i, i + 1U, i + 2U});
    }
    ColliderComponent collider{};
    const ColliderFitResult r = FitColliderToMesh(mesh, ColliderFitMode::ConvexHull, collider);
    ASSERT_TRUE(r.fitted);
    ASSERT_EQ(collider.shapeType, ColliderShapeType::ConvexHull);
    EXPECT_LE(collider.convexPoints.size(), kMaximumColliderConvexPoints);
    EXPECT_GE(collider.convexPoints.size(), 100U);
    float top = -100.0F;
    for (const Math::Vector3& p : collider.convexPoints) {
        top = std::max(top, p.y);
    }
    EXPECT_GT(top, 2.95F);
}

TEST(ColliderFitTest, AMeshWithNothingToFitIsRefused) {
    ColliderComponent collider{};
    const ColliderFitResult r = FitColliderToMesh(Asset::MeshAsset{}, ColliderFitMode::Auto, collider);
    EXPECT_FALSE(r.fitted);
    EXPECT_FALSE(r.note.empty());
}

} // namespace
} // namespace AE::Scene::Tests
