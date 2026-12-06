// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "terrain_3d.h"

#include <cmath>
#include <optional>

#include <gtest/gtest.h>

#include "entity_manager.h"
#include "event_system.h"
#include "memory_manager.h"
#include "raycast_system.h"
#include "scene_graph.h"
#include "transform_component.h"

namespace AE::Scene::Tests {
namespace {

class TerrainColliderTest : public ::testing::Test {
protected:
    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    EntityManager entityManager{memoryManager.GetDefaultAllocator(), eventSystem};
    SceneGraph sceneGraph;
    Physics::RaycastSystem raycastSystem;

    Entity MakeTerrain(const Math::Vector3 position, Terrain3DComponent terrain) {
        Terrain3D::InitializeHeightData(terrain);
        const Entity entity = entityManager.CreateEntity();
        TransformComponent local;
        local.localPosition = position;
        sceneGraph.AttachTransform(entityManager, entity, local);
        sceneGraph.Update(entityManager);
        entityManager.AddComponent<Terrain3DComponent>(entity, terrain);
        return entity;
    }

    [[nodiscard]] std::optional<Physics::RaycastHit> Down(const float x, const float z) {
        Physics::RaycastQuery query{};
        query.ray = {{x, 100.0F, z}, {0.0F, -1.0F, 0.0F}};
        query.maxDistance = 200.0F;
        return raycastSystem.Raycast(entityManager, query);
    }
};

TEST_F(TerrainColliderTest, HeightfieldFollowsTheDrawnSurface) {
    Terrain3DComponent terrain{};
    terrain.resolution = 33U;
    terrain.size = {32.0F, 32.0F};
    terrain.heightScale = 10.0F;
    Terrain3D::InitializeHeightData(terrain);
    Terrain3D::Sculpt(terrain, 4.0F, -6.0F, 5.0F, 0.5F);

    ColliderComponent collider{};
    ASSERT_TRUE(Terrain3D::BuildHeightfieldCollider(terrain, collider));
    EXPECT_EQ(collider.shapeType, ColliderShapeType::Heightfield);
    EXPECT_EQ(collider.heightfield.columns, 33U);
    EXPECT_NEAR(collider.heightfield.cellSizeX, 1.0F, 1e-5F);
    // Every collider sample is the height the mesh is drawn at; at the grid points that is exact.
    const float half = 0.5F * 32.0F;
    for (std::uint32_t row = 0U; row < 33U; row += 4U) {
        for (std::uint32_t col = 0U; col < 33U; col += 4U) {
            const float expected = Terrain3D::SampleHeightLocal(terrain, static_cast<float>(col) - half,
                                                                    static_cast<float>(row) - half);
            EXPECT_NEAR(collider.heightfield.heights[static_cast<std::size_t>(row) * 33U + col], expected, 1e-4F);
        }
    }
}

TEST_F(TerrainColliderTest, FinerTerrainIsResampledToTheColliderLimit) {
    Terrain3DComponent terrain{};
    terrain.resolution = 512U;
    terrain.size = {100.0F, 50.0F};
    Terrain3D::InitializeHeightData(terrain);
    Terrain3D::Sculpt(terrain, 10.0F, 5.0F, 8.0F, 0.4F);
    ColliderComponent collider{};
    ASSERT_TRUE(Terrain3D::BuildHeightfieldCollider(terrain, collider));
    EXPECT_EQ(collider.heightfield.columns, kMaximumColliderHeightfieldDimension);
    EXPECT_NEAR(collider.heightfield.cellSizeX * static_cast<float>(collider.heightfield.columns - 1U), 100.0F, 1e-3F);
    EXPECT_NEAR(collider.heightfield.cellSizeZ * static_cast<float>(collider.heightfield.rows - 1U), 50.0F, 1e-3F);
    EXPECT_TRUE(IsColliderComponentValid(collider));
}

TEST_F(TerrainColliderTest, SyncGivesTheTerrainACollidersoARayHitsTheGround) {
    Terrain3DComponent terrain{};
    terrain.resolution = 33U;
    terrain.size = {32.0F, 32.0F};
    terrain.heightScale = 10.0F;
    const Entity entity = MakeTerrain({0.0F, 2.0F, 0.0F}, terrain);
    EXPECT_FALSE(entityManager.HasComponent<ColliderComponent>(entity));
    EXPECT_EQ(Terrain3D::SyncColliders(entityManager), 1U);
    ASSERT_TRUE(entityManager.HasComponent<ColliderComponent>(entity));
    sceneGraph.Update(entityManager);
    const auto hit = Down(3.0F, -4.0F);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->entity, entity);
    EXPECT_NEAR(hit->point.y, 2.0F, 1e-3F); // flat terrain sitting at the entity's height
}

TEST_F(TerrainColliderTest, SculptingRebuildsTheColliderAndAnUnchangedTerrainDoesNot) {
    Terrain3DComponent terrain{};
    terrain.resolution = 33U;
    terrain.size = {32.0F, 32.0F};
    terrain.heightScale = 10.0F;
    const Entity entity = MakeTerrain({0.0F, 0.0F, 0.0F}, terrain);
    ASSERT_EQ(Terrain3D::SyncColliders(entityManager), 1U);
    EXPECT_EQ(Terrain3D::SyncColliders(entityManager), 0U);

    Terrain3DComponent& live = entityManager.GetComponent<Terrain3DComponent>(entity);
    Terrain3D::Sculpt(live, 0.0F, 0.0F, 6.0F, 0.6F);
    ++live.editRevision;
    EXPECT_EQ(Terrain3D::SyncColliders(entityManager), 1U);
    sceneGraph.Update(entityManager);
    const auto hit = Down(0.0F, 0.0F);
    ASSERT_TRUE(hit.has_value());
    EXPECT_GT(hit->point.y, 0.3F); // the raised hill is solid
    EXPECT_NEAR(hit->point.y, Terrain3D::SampleHeightLocal(live, 0.0F, 0.0F), 0.2F);
}

TEST_F(TerrainColliderTest, ColliderTheAuthorMadeIsNeverReplacedAndTheirSettingsSurviveARebuild) {
    Terrain3DComponent terrain{};
    terrain.resolution = 17U;
    terrain.size = {16.0F, 16.0F};
    const Entity own = MakeTerrain({0.0F, 0.0F, 0.0F}, terrain);
    ColliderComponent box{};
    box.collisionLayer = 4U;
    entityManager.AddComponent<ColliderComponent>(own, box);
    EXPECT_EQ(Terrain3D::SyncColliders(entityManager), 0U);
    EXPECT_EQ(entityManager.GetComponent<ColliderComponent>(own).shapeType, ColliderShapeType::Box);

    const Entity generated = MakeTerrain({40.0F, 0.0F, 0.0F}, terrain);
    ASSERT_EQ(Terrain3D::SyncColliders(entityManager), 1U);
    ColliderComponent& made = entityManager.GetComponent<ColliderComponent>(generated);
    made.collisionLayer = 8U;
    made.friction = 0.9F;
    Terrain3DComponent& live = entityManager.GetComponent<Terrain3DComponent>(generated);
    ++live.editRevision;
    ASSERT_EQ(Terrain3D::SyncColliders(entityManager), 1U);
    EXPECT_EQ(entityManager.GetComponent<ColliderComponent>(generated).collisionLayer, 8U);
    EXPECT_FLOAT_EQ(entityManager.GetComponent<ColliderComponent>(generated).friction, 0.9F);
}

} // namespace
} // namespace AE::Scene::Tests
