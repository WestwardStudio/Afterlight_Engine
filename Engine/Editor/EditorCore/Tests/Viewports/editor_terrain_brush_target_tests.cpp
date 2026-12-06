// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <gtest/gtest.h>

#include <numbers>

#include "collider_component.h"
#include "editor_tooling_services.h"
#include "entity_manager.h"
#include "event_system.h"
#include "mesh_component.h"
#include "memory_manager.h"
#include "primitive_mesh_component.h"
#include "rigid_3d_component.h"
#include "world_transform_component.h"

namespace AE::Editor {
namespace {

struct TerrainBrushFixture {
    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    Scene::EntityManager em{memoryManager.GetDefaultAllocator(), eventSystem};

    // A Basic Mesh Plane `size` metres across at `at`, the way the editor makes a Floor.
    Scene::Entity Plane(const Math::Vector3 at, const float size) {
        const Scene::Entity entity = em.CreateEntity();
        Scene::TransformComponent transform{};
        transform.localPosition = at;
        transform.localScale = Math::Vector3{size, 1.0F, size};
        em.AddComponent<Scene::TransformComponent>(entity, transform);
        Scene::WorldTransformComponent world{};
        world.worldPosition = at;
        world.worldScale = transform.localScale;
        em.AddComponent<Scene::WorldTransformComponent>(entity, world);
        em.AddComponent<Scene::PrimitiveMeshComponent>(entity, Scene::PrimitiveMeshComponent{Scene::PrimitiveMeshKind::Plane});
        return entity;
    }
};

TEST(EditorTerrainBrushTargetTest, APlaneIsConvertedAndThenSculptedWhereTheCursorWas) {
    TerrainBrushFixture f;
    const Scene::Entity floor = f.Plane(Math::Vector3{10.0F, 0.0F, 0.0F}, 20.0F);
    // 4 m along +X and 2 m along +Z of the plane's middle.
    const EditorTerrainBrushTarget target = ResolveEditorTerrainBrushTarget(f.em, floor, {14.0F, 0.0F, 2.0F});
    ASSERT_EQ(target.status, EditorTerrainBrushStatus::ConvertsPlane);
    EXPECT_NEAR(target.localX, 4.0F, 1e-4F);
    EXPECT_NEAR(target.localZ, 2.0F, 1e-4F);

    ASSERT_TRUE(ConvertEditorPlaneToTerrain(f.em, floor));
    EXPECT_FALSE(f.em.HasComponent<Scene::PrimitiveMeshComponent>(floor));
    ASSERT_TRUE(f.em.HasComponent<Scene::Terrain3DComponent>(floor));
    Scene::Terrain3DComponent& terrain = f.em.GetComponent<Scene::Terrain3DComponent>(floor);
    EXPECT_NEAR(terrain.size.x, 20.0F, 1e-4F) << "as big in metres as the plane was";
    EXPECT_NEAR(terrain.size.y, 20.0F, 1e-4F);
    const Math::Vector3 scaleAfter = f.em.GetComponent<Scene::TransformComponent>(floor).localScale;
    EXPECT_TRUE(scaleAfter.x == 1.0F && scaleAfter.y == 1.0F && scaleAfter.z == 1.0F);

    EditorTerrainBrushSettings brush{};
    brush.radiusMetres = 3.0F;
    brush.strength = 2.0F;
    const float before = Scene::Terrain3D::SampleHeightLocal(terrain, target.localX, target.localZ);
    ApplyEditorTerrainBrushStroke(terrain, target.localX, target.localZ, brush, 0.5F);
    EXPECT_GT(Scene::Terrain3D::SampleHeightLocal(terrain, target.localX, target.localZ), before);
    EXPECT_FLOAT_EQ(Scene::Terrain3D::SampleHeightLocal(terrain, -8.0F, -8.0F), 0.0F) << "far from the brush stays flat";
    EXPECT_TRUE(f.em.GetComponent<Scene::WorldTransformComponent>(floor).dirty) << "the scene graph must recompute the world scale";
    EXPECT_FALSE(ConvertEditorPlaneToTerrain(f.em, floor)) << "a Terrain is not converted twice";
}

TEST(EditorTerrainBrushTargetTest, ConvertingAPlaneKeepsItsMaterialAndDropsTheEmptyMeshSlot) {
    TerrainBrushFixture f;
    const Scene::Entity floor = f.Plane(Math::Vector3{0.0F, 0.0F, 0.0F}, 8.0F);
    const Asset::AssetGuid material{4242U};
    f.em.GetComponent<Scene::PrimitiveMeshComponent>(floor).materialGuid = material;
    f.em.AddComponent<Scene::MeshComponent>(floor, Scene::MeshComponent{});

    ASSERT_TRUE(ConvertEditorPlaneToTerrain(f.em, floor));
    EXPECT_EQ(f.em.GetComponent<Scene::Terrain3DComponent>(floor).materialGuid, material)
        << "the ground keeps the look the plane had, and the renderer now draws it";
    EXPECT_FALSE(f.em.HasComponent<Scene::MeshComponent>(floor))
        << "an empty Mesh slot left on a Terrain invites a second layer of ground";
}

TEST(EditorTerrainBrushTargetTest, AModelOnTheSameObjectIsKeptWhenAPlaneBecomesATerrain) {
    TerrainBrushFixture f;
    const Scene::Entity floor = f.Plane(Math::Vector3{0.0F, 0.0F, 0.0F}, 8.0F);
    Scene::MeshComponent mesh{};
    mesh.meshGuid = Asset::AssetGuid{77U};
    f.em.AddComponent<Scene::MeshComponent>(floor, mesh);
    ASSERT_TRUE(ConvertEditorPlaneToTerrain(f.em, floor));
    EXPECT_TRUE(f.em.HasComponent<Scene::MeshComponent>(floor)) << "only an empty slot is removed";
}

TEST(EditorTerrainBrushTargetTest, ATerrainIsFoundThroughItsRotationAndScale) {
    TerrainBrushFixture f;
    const Scene::Entity entity = f.em.CreateEntity();
    Scene::Terrain3DComponent terrain{};
    terrain.size = Math::Vector2{10.0F, 10.0F};
    f.em.AddComponent<Scene::Terrain3DComponent>(entity, terrain);
    Scene::WorldTransformComponent world{};
    world.worldPosition = Math::Vector3{5.0F, 0.0F, 5.0F};
    // A quarter turn about Y, and twice as big.
    ASSERT_TRUE(Math::TryMakeAxisAngle(Math::Vector3{0.0F, 1.0F, 0.0F}, std::numbers::pi_v<float> * 0.5F, world.worldRotation));
    world.worldScale = Math::Vector3{2.0F, 1.0F, 2.0F};
    f.em.AddComponent<Scene::WorldTransformComponent>(entity, world);

    // The terrain's local +X (3 units) is 6 m in the world, turned a quarter: it lands on world -Z of the middle.
    const Math::Vector3 world3 = Scene::TransformWorldPoint(world, Math::Vector3{3.0F, 0.0F, 1.0F});
    const EditorTerrainBrushTarget target = ResolveEditorTerrainBrushTarget(f.em, entity, {world3.x, world3.y, world3.z});
    ASSERT_EQ(target.status, EditorTerrainBrushStatus::Ready);
    EXPECT_NEAR(target.localX, 3.0F, 1e-3F);
    EXPECT_NEAR(target.localZ, 1.0F, 1e-3F);
}

TEST(EditorTerrainBrushTargetTest, PastTheEdgeNothingIsSculpted) {
    TerrainBrushFixture f;
    const Scene::Entity floor = f.Plane(Math::Vector3{}, 10.0F);
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, floor, {4.9F, 0.0F, 0.0F}).status, EditorTerrainBrushStatus::ConvertsPlane);
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, floor, {5.1F, 0.0F, 0.0F}).status, EditorTerrainBrushStatus::OutsideTerrain);
    // A Terrain as the scene graph would place it after the conversion: its metres, no scale.
    const Scene::Entity ground = f.Plane(Math::Vector3{}, 1.0F);
    ASSERT_TRUE(ConvertEditorPlaneToTerrain(f.em, ground));
    f.em.GetComponent<Scene::Terrain3DComponent>(ground).size = Math::Vector2{10.0F, 10.0F};
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, ground, {4.9F, 0.0F, 0.0F}).status, EditorTerrainBrushStatus::Ready);
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, ground, {0.0F, 0.0F, -5.1F}).status, EditorTerrainBrushStatus::OutsideTerrain);
}

TEST(EditorTerrainBrushTargetTest, APlaneWithAFloorColliderBecomesATerrainWhoseColliderFollowsIt) {
    TerrainBrushFixture f;
    const Scene::Entity floor = f.Plane(Math::Vector3{}, 10.0F);
    f.em.AddComponent<Scene::ColliderComponent>(floor, Scene::ColliderComponent{});
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, floor, {0.0F, 0.0F, 0.0F}).status, EditorTerrainBrushStatus::ConvertsPlane);
    ASSERT_TRUE(ConvertEditorPlaneToTerrain(f.em, floor));
    EXPECT_FALSE(f.em.HasComponent<Scene::ColliderComponent>(floor)) << "the flat floor box is gone";
    EXPECT_EQ(Scene::Terrain3D::SyncColliders(f.em), 1U);
    ASSERT_TRUE(f.em.HasComponent<Scene::ColliderComponent>(floor));
    EXPECT_EQ(f.em.GetComponent<Scene::ColliderComponent>(floor).shapeType, Scene::ColliderShapeType::Heightfield);
}

TEST(EditorTerrainBrushTargetTest, EverythingElseIsSaidAloudNotIgnored) {
    TerrainBrushFixture f;
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, Scene::Entity{}, {0.0F, 0.0F, 0.0F}).status, EditorTerrainBrushStatus::NothingSelected);
    const Scene::Entity cube = f.em.CreateEntity();
    f.em.AddComponent<Scene::PrimitiveMeshComponent>(cube, Scene::PrimitiveMeshComponent{Scene::PrimitiveMeshKind::Cube});
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, cube, {0.0F, 0.0F, 0.0F}).status, EditorTerrainBrushStatus::NotATerrain);
    const Scene::Entity solid = f.Plane(Math::Vector3{}, 4.0F);
    f.em.AddComponent<Scene::Rigid3DComponent>(solid, Scene::Rigid3DComponent{});
    EXPECT_EQ(ResolveEditorTerrainBrushTarget(f.em, solid, {0.0F, 0.0F, 0.0F}).status, EditorTerrainBrushStatus::PlaneHasPhysics);
    EXPECT_FALSE(ConvertEditorPlaneToTerrain(f.em, solid)) << "a plane that is a moving body is left alone";
    EXPECT_TRUE(f.em.HasComponent<Scene::PrimitiveMeshComponent>(solid));
    for (const auto status : {EditorTerrainBrushStatus::ConvertsPlane, EditorTerrainBrushStatus::NothingSelected,
                              EditorTerrainBrushStatus::NotATerrain, EditorTerrainBrushStatus::PlaneHasPhysics,
                              EditorTerrainBrushStatus::OutsideTerrain}) {
        EXPECT_NE(std::string(DescribeEditorTerrainBrushStatus(status)), "") << static_cast<int>(status);
    }
    EXPECT_EQ(std::string(DescribeEditorTerrainBrushStatus(EditorTerrainBrushStatus::Ready)), "");
}

} // namespace
} // namespace AE::Editor
