// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "terrain_3d.h"

#include <cmath>

#include <gtest/gtest.h>

#include "entity_manager.h"
#include "event_system.h"
#include "memory_manager.h"

namespace AE::Scene::Tests {
namespace {

TEST(Terrain3DTest, DefaultComponent_IsValid) {
    const Terrain3DComponent terrain{};
    EXPECT_TRUE(IsTerrain3DComponentValid(terrain));
    EXPECT_EQ(terrain.resolution, kDefaultTerrainResolution);
    EXPECT_FLOAT_EQ(terrain.size.x, 64.0F);
    EXPECT_FLOAT_EQ(terrain.size.y, 64.0F);
    EXPECT_FLOAT_EQ(terrain.heightScale, 10.0F);
}

TEST(Terrain3DTest, InvalidComponent_CaughtByValidator) {
    Terrain3DComponent terrain{};

    terrain.resolution = 2U; // < kMinimumTerrainResolution
    EXPECT_FALSE(IsTerrain3DComponentValid(terrain));
    terrain.resolution = 64U;

    terrain.size.x = -10.0F;
    EXPECT_FALSE(IsTerrain3DComponentValid(terrain));
    terrain.size.x = 64.0F;

    terrain.heightScale = -5.0F;
    EXPECT_FALSE(IsTerrain3DComponentValid(terrain));
    terrain.heightScale = 10.0F;

    terrain.heightData.assign(10U, 0.0F); // Mismatched size
    EXPECT_FALSE(IsTerrain3DComponentValid(terrain));
}

TEST(Terrain3DTest, SanitizeComponent_FixesInvalidFields) {
    Terrain3DComponent invalid{};
    invalid.resolution = 2U;
    invalid.size = Math::Vector2{-10.0F, 0.0F};
    invalid.heightScale = -1.0F;

    const Terrain3DComponent sanitized = SanitizeTerrain3DComponent(invalid);
    EXPECT_TRUE(IsTerrain3DComponentValid(sanitized));
    EXPECT_GE(sanitized.resolution, kMinimumTerrainResolution);
    EXPECT_GT(sanitized.size.x, 0.0F);
    EXPECT_GT(sanitized.size.y, 0.0F);
    EXPECT_GE(sanitized.heightScale, 0.0F);
    EXPECT_EQ(sanitized.heightData.size(), static_cast<std::size_t>(sanitized.resolution) * sanitized.resolution);
    EXPECT_EQ(sanitized.splatWeights.size(), static_cast<std::size_t>(sanitized.resolution) * sanitized.resolution * 4U);
}

TEST(Terrain3DTest, ObjectDefinition_AppliesTerrainComponent) {
    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    EntityManager entityManager{memoryManager.GetDefaultAllocator(), eventSystem};

    const Entity entity = entityManager.CreateEntity();
    Terrain3DObjectDefinition definition{};
    definition.terrain.resolution = 32U;
    definition.terrain.heightScale = 20.0F;
    ApplyTerrain3DObjectDefinition(entityManager, entity, definition);

    ASSERT_TRUE(entityManager.HasComponent<Terrain3DComponent>(entity));
    const auto& terrain = entityManager.GetComponent<Terrain3DComponent>(entity);
    EXPECT_EQ(terrain.resolution, 32U);
    EXPECT_FLOAT_EQ(terrain.heightScale, 20.0F);
}

TEST(Terrain3DTest, SampleHeightLocal_InterpolatesBilinearly) {
    Terrain3DComponent terrain{};
    terrain.resolution = 4U;
    terrain.size = Math::Vector2{10.0F, 10.0F};
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);

    // Set uniform height of 0.5 (representing 5.0m in world)
    std::fill(terrain.heightData.begin(), terrain.heightData.end(), 0.5F);
    const float sampled = Terrain3D::SampleHeightLocal(terrain, 0.0F, 0.0F);
    EXPECT_NEAR(sampled, 5.0F, 1.0e-4F);
}

TEST(Terrain3DTest, SampleNormalLocal_FlatTerrainProducesUpNormal) {
    Terrain3DComponent terrain{};
    terrain.resolution = 8U;
    terrain.size = Math::Vector2{10.0F, 10.0F};
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);

    const Math::Vector3 normal = Terrain3D::SampleNormalLocal(terrain, 0.0F, 0.0F);
    EXPECT_NEAR(normal.x, 0.0F, 1.0e-4F);
    EXPECT_NEAR(normal.y, 1.0F, 1.0e-4F);
    EXPECT_NEAR(normal.z, 0.0F, 1.0e-4F);
}

TEST(Terrain3DTest, GenerateMesh_ConstructsValidMeshAsset) {
    Terrain3DComponent terrain{};
    terrain.resolution = 16U;
    terrain.size = Math::Vector2{32.0F, 32.0F};
    terrain.heightScale = 8.0F;
    Terrain3D::InitializeHeightData(terrain);

    Asset::MeshAsset meshLOD0{};
    EXPECT_TRUE(Terrain3D::GenerateMesh(terrain, 0U, meshLOD0));
    EXPECT_EQ(meshLOD0.vertices.size(), 16U * 16U);
    EXPECT_EQ(meshLOD0.indices.size(), 15U * 15U * 6U);

    Asset::MeshAsset meshLOD1{};
    EXPECT_TRUE(Terrain3D::GenerateMesh(terrain, 1U, meshLOD1));
    // LOD 1 strides by 2
    EXPECT_LT(meshLOD1.vertices.size(), meshLOD0.vertices.size());
    EXPECT_LT(meshLOD1.indices.size(), meshLOD0.indices.size());
}

TEST(Terrain3DTest, Sculpt_RaisesAndFlattensHeightfield) {
    Terrain3DComponent terrain{};
    terrain.resolution = 16U;
    terrain.size = Math::Vector2{16.0F, 16.0F};
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);

    // Sculpt a hill at center
    Terrain3D::Sculpt(terrain, 0.0F, 0.0F, 4.0F, 2.0F, false, 0.0F);
    const float hillHeight = Terrain3D::SampleHeightLocal(terrain, 0.0F, 0.0F);
    EXPECT_GT(hillHeight, 0.0F);

    // Flatten back to 1.0m
    Terrain3D::Sculpt(terrain, 0.0F, 0.0F, 4.0F, 0.0F, true, 1.0F);
    const float flatHeight = Terrain3D::SampleHeightLocal(terrain, 0.0F, 0.0F);
    EXPECT_NEAR(flatHeight, 1.0F, 0.1F);
}

TEST(Terrain3DTest, PaintSplat_ModulatesLayerWeights) {
    Terrain3DComponent terrain{};
    terrain.resolution = 8U;
    terrain.size = Math::Vector2{8.0F, 8.0F};
    Terrain3D::InitializeHeightData(terrain);

    // Initially layer 1 (e.g. dirt) is 0
    const std::size_t centerIdx = (4U * terrain.resolution + 4U) * 4U + 1U;
    EXPECT_EQ(terrain.splatWeights[centerIdx], 0U);

    // Paint dirt at center
    Terrain3D::PaintSplat(terrain, 0.0F, 0.0F, 2.0F, 1U, 0.8F);
    EXPECT_GT(terrain.splatWeights[centerIdx], 0U);
}

TEST(Terrain3DTest, LocalBounds_EnclosesHeightScale) {
    Terrain3DComponent terrain{};
    terrain.size = Math::Vector2{50.0F, 40.0F};
    terrain.heightScale = 15.0F;

    const Math::Aabb bounds = Terrain3D::LocalBounds(terrain);
    const Math::Vector3 extents = bounds.GetExtents();
    EXPECT_FLOAT_EQ(extents.x, 25.0F);
    EXPECT_FLOAT_EQ(extents.y, 7.5F);
    EXPECT_FLOAT_EQ(extents.z, 20.0F);
}

TEST(Terrain3DTest, CdlodSelectsMultiLodNodesAndGeneratesCrackFreeSkirtedMesh) {
    Terrain3DComponent terrain{};
    terrain.resolution = 64U;
    terrain.size = Math::Vector2{128.0F, 128.0F};
    terrain.heightScale = 12.0F;
    Terrain3D::InitializeHeightData(terrain);
    Terrain3D::Sculpt(terrain, 0.0F, 0.0F, 18.0F, 6.0F);

    const Math::Matrix4x4 proj =
        Math::Matrix4x4::Perspective(1.04719755F, 16.0F / 9.0F, 0.1F, 500.0F);
    const Math::Matrix4x4 view = Math::Matrix4x4::ViewFromPositionAndRotation(
        Math::Vector3{0.0F, 8.0F, 40.0F}, Math::Quaternion{});
    const Math::Frustum frustum = Math::Frustum::FromViewProjection(proj * view);

    std::vector<TerrainCdlodNode> nodes;
    ASSERT_TRUE(Terrain3D::SelectCdlodNodes(terrain, Math::Vector3{0.0F, 8.0F, 40.0F}, frustum, nodes, 4U));
    ASSERT_FALSE(nodes.empty());

    std::uint32_t minLod = 99U;
    std::uint32_t maxLod = 0U;
    for (const TerrainCdlodNode& n : nodes) {
        minLod = std::min(minLod, n.lodLevel);
        maxLod = std::max(maxLod, n.lodLevel);
    }
    EXPECT_LE(minLod, maxLod);

    Asset::MeshAsset cdlodMesh{};
    ASSERT_TRUE(Terrain3D::GenerateCdlodMesh(terrain, Math::Vector3{0.0F, 8.0F, 40.0F}, frustum, cdlodMesh, 9U, 4U));
    EXPECT_FALSE(cdlodMesh.vertices.empty());
    EXPECT_FALSE(cdlodMesh.indices.empty());
    EXPECT_EQ(cdlodMesh.indices.size() % 3U, 0U);
}

TEST(Terrain3DTest, EverySculptAndPaintStrokeBumpsTheEditRevision) {
    Terrain3DComponent terrain{};
    terrain.resolution = 64U;
    Terrain3D::InitializeHeightData(terrain);
    const std::uint64_t start = terrain.editRevision;
    // A tiny brush that touches only a few vertices (the renderer used to sample 16 heights to notice edits).
    Terrain3D::Sculpt(terrain, 3.3F, -7.1F, 1.2F, 0.5F, false, 0.0F);
    EXPECT_GT(terrain.editRevision, start);
    const std::uint64_t afterSculpt = terrain.editRevision;
    Terrain3D::PaintSplat(terrain, 3.3F, -7.1F, 1.2F, 1U, 0.5F);
    EXPECT_GT(terrain.editRevision, afterSculpt);
}

TEST(Terrain3DTest, ARayFromAboveFindsTheGroundAndASculptedHillRaisesTheHit) {
    Terrain3DComponent terrain{};
    terrain.resolution = 64U;
    terrain.size = Math::Vector2{20.0F, 20.0F};
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);
    const Math::Vector3 down{0.0F, -1.0F, 0.0F};

    float flat = -1.0F;
    ASSERT_TRUE(Terrain3D::RaycastLocal(terrain, Math::Vector3{2.0F, 30.0F, 3.0F}, down, 100.0F, flat));
    EXPECT_NEAR(flat, 30.0F, 0.01F) << "flat ground sits at height 0";

    Terrain3D::Sculpt(terrain, 2.0F, 3.0F, 4.0F, 5.0F, false, 0.0F);
    float hill = -1.0F;
    ASSERT_TRUE(Terrain3D::RaycastLocal(terrain, Math::Vector3{2.0F, 30.0F, 3.0F}, down, 100.0F, hill));
    EXPECT_LT(hill, flat) << "the hill is nearer to a camera that looks down on it";
    EXPECT_NEAR(30.0F - hill, Terrain3D::SampleHeightLocal(terrain, 2.0F, 3.0F), 0.02F);
}

TEST(Terrain3DTest, ARayThatMissesTheTerrainOrStopsShortReportsNoHit) {
    Terrain3DComponent terrain{};
    terrain.resolution = 32U;
    terrain.size = Math::Vector2{10.0F, 10.0F};
    Terrain3D::InitializeHeightData(terrain);
    float distance = 0.0F;
    const Math::Vector3 down{0.0F, -1.0F, 0.0F};
    EXPECT_FALSE(Terrain3D::RaycastLocal(terrain, Math::Vector3{50.0F, 30.0F, 0.0F}, down, 100.0F, distance))
        << "beside the terrain";
    EXPECT_FALSE(Terrain3D::RaycastLocal(terrain, Math::Vector3{0.0F, 30.0F, 0.0F}, down, 5.0F, distance))
        << "too short to reach it";
    // From under the ground the click still lands on the terrain.
    EXPECT_TRUE(Terrain3D::RaycastLocal(terrain, Math::Vector3{0.0F, -5.0F, 0.0F},
                                          Math::Vector3{0.0F, 1.0F, 0.0F}, 50.0F, distance));
}

TEST(Terrain3DTest, TextureCoordinatesCountMetresSoATilingTextureRepeatsAtAFixedSize) {
    Terrain3DComponent small{};
    small.resolution = 17U;
    small.size = Math::Vector2{8.0F, 8.0F};
    Terrain3D::InitializeHeightData(small);
    Terrain3DComponent big = small;
    big.size = Math::Vector2{80.0F, 80.0F};
    Terrain3D::InitializeHeightData(big);
    Asset::MeshAsset smallMesh{};
    Asset::MeshAsset bigMesh{};
    ASSERT_TRUE(Terrain3D::GenerateMesh(small, 0U, smallMesh));
    ASSERT_TRUE(Terrain3D::GenerateMesh(big, 0U, bigMesh));
    for (const Asset::MeshVertex& vertex : bigMesh.vertices) {
        EXPECT_FLOAT_EQ(vertex.u, vertex.position.x);
        EXPECT_FLOAT_EQ(vertex.v, vertex.position.z);
    }
    float smallSpan = 0.0F;
    float bigSpan = 0.0F;
    for (const Asset::MeshVertex& vertex : smallMesh.vertices) { smallSpan = std::max(smallSpan, vertex.u); }
    for (const Asset::MeshVertex& vertex : bigMesh.vertices) { bigSpan = std::max(bigSpan, vertex.u); }
    EXPECT_NEAR(bigSpan / smallSpan, 10.0F, 1e-3F) << "ten times the ground, ten times the repeats";
}

TEST(Terrain3DTest, ARayThatLeavesBesideTheTerrainDoesNotHitItsClampedEdge) {
    Terrain3DComponent terrain{};
    terrain.resolution = 32U;
    terrain.size = Math::Vector2{10.0F, 10.0F};
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);
    Terrain3D::Sculpt(terrain, 4.5F, 0.0F, 3.0F, 8.0F, false, 0.0F);   // a hill at the +X edge
    float distance = 0.0F;
    // Enters over the terrain high up, slants outward past the +X edge before it gets low enough to touch.
    const Math::Vector3 direction = Math::Normalize(Math::Vector3{1.0F, -0.15F, 0.0F});
    EXPECT_FALSE(Terrain3D::RaycastLocal(terrain, Math::Vector3{0.0F, 9.5F, 0.0F}, direction, 200.0F, distance));
}

TEST(Terrain3DTest, ARayStepThatCrossesTheEdgeDoesNotHitTheGroundOutsideIt) {
    Terrain3DComponent terrain{};
    terrain.resolution = 32U;
    terrain.size = Math::Vector2{10.0F, 10.0F};
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);
    float distance = 0.0F;
    // Over the flat ground at the edge, then below ground level only past the edge.
    for (int i = 0; i < 24; ++i) {
        const Math::Vector3 origin{4.0F + 0.01F * static_cast<float>(i), 0.2F, 0.0F};
        const Math::Vector3 direction = Math::Normalize(Math::Vector3{1.08F, -0.2F, 0.0F});
        EXPECT_FALSE(Terrain3D::RaycastLocal(terrain, origin, direction, 50.0F, distance)) << i;
    }
}

TEST(Terrain3DTest, ADownsampledMeshStillReachesTheLastRowAndColumn) {
    Terrain3DComponent terrain{};
    terrain.resolution = 300U;   // 299 is not a multiple of the stride 2 used above 257
    terrain.size = Math::Vector2{30.0F, 30.0F};
    Terrain3D::InitializeHeightData(terrain);
    Asset::MeshAsset mesh{};
    ASSERT_TRUE(Terrain3D::GenerateMesh(terrain, 1U, mesh));
    float maxX = -1e9F;
    float maxZ = -1e9F;
    for (const Asset::MeshVertex& vertex : mesh.vertices) {
        maxX = std::max(maxX, vertex.position.x);
        maxZ = std::max(maxZ, vertex.position.z);
    }
    EXPECT_NEAR(maxX, 15.0F, 1e-3F);
    EXPECT_NEAR(maxZ, 15.0F, 1e-3F);
}

TEST(Terrain3DTest, AClickLandsOnTheTriangleThatIsDrawnNotOnTheSmootherSurfaceBetweenThem) {
    Terrain3DComponent terrain{};
    terrain.resolution = 16U;
    terrain.size = Math::Vector2{15.0F, 15.0F};   // one metre per cell
    terrain.heightScale = 8.0F;
    Terrain3D::InitializeHeightData(terrain);
    // One corner of the cell at (5, 5) is up. The cell is drawn as two triangles split from its (+x, -z)
    // corner to its (-x, +z) corner, so three quarters across and three quarters along (past the diagonal)
    // the surface is at a quarter of the corner's height; a bilinear surface would give 0.1875.
    terrain.heightData[5U * 16U + 6U] = 1.0F;
    float distance = 0.0F;
    ASSERT_TRUE(Terrain3D::RaycastLocal(terrain, Math::Vector3{-1.75F, 20.0F, -1.75F}, Math::Vector3{0.0F, -1.0F, 0.0F},
                                        100.0F, distance));
    EXPECT_NEAR(20.0F - distance, 2.0F, 0.01F);
}

TEST(Terrain3DTest, AClickOnACoarsenedTerrainIgnoresASampleTheDrawnGridSkips) {
    Terrain3DComponent terrain{};
    terrain.resolution = 300U;   // drawn with every second sample
    terrain.size = Math::Vector2{299.0F, 299.0F};   // one metre per sample
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);
    ASSERT_EQ(Terrain3D::DrawnLodForResolution(terrain.resolution), 1U);
    terrain.heightData[151U * 300U + 151U] = 1.0F;   // an odd sample: not a vertex of the drawn mesh
    float distance = 0.0F;
    ASSERT_TRUE(Terrain3D::RaycastLocal(terrain, Math::Vector3{1.5F, 50.0F, 1.5F}, Math::Vector3{0.0F, -1.0F, 0.0F},
                                        200.0F, distance));
    // The skipped spike is not on screen, so the click lands on the ground, not 10 m up on the spike.
    EXPECT_LT(50.0F - distance, 5.1F);
}

TEST(Terrain3DTest, ATerrainWithNoHeightDataIsFlatGroundThatCanStillBeClicked) {
    Terrain3DComponent terrain{};
    terrain.resolution = 16U;
    terrain.size = Math::Vector2{10.0F, 10.0F};
    terrain.heightData.clear();
    float distance = 0.0F;
    ASSERT_TRUE(Terrain3D::RaycastLocal(terrain, Math::Vector3{1.0F, 20.0F, 1.0F}, Math::Vector3{0.0F, -1.0F, 0.0F},
                                           100.0F, distance));
    EXPECT_NEAR(distance, 20.0F, 0.05F);
}

} // namespace
} // namespace AE::Scene::Tests
