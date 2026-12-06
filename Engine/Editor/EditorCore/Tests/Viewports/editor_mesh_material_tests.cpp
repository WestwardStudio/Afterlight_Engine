// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <optional>

#include <gtest/gtest.h>

#include "Support/test_scratch.h"
#include "asset_database.h"
#include "editor.h"
#include "engine_core.h"
#include "mesh_component.h"
#include "primitive_mesh_component.h"
#include "scene_object_type.h"

namespace AE::Editor::Tests {
namespace {

[[nodiscard]] Core::EngineConfig MakeConfig() {
    Core::EngineConfig config{};
    config.headless = true;
    config.logFilePath = "ae_editor_mesh_material_tests.log";
    config.settingsFilePath = "ae_editor_mesh_material_tests_settings.json";
    config.projectSettingsFilePath = "ae_editor_mesh_material_tests_project_settings.json";
    config.inputMapFilePath = "ae_editor_mesh_material_tests_input_map.json";
    config.assetDatabaseFilePath = "ae_editor_mesh_material_tests_assets.json";
    config.saveDirectoryPath = "ae_editor_mesh_material_tests_saves";
    config.shaderCachePath = "ae_editor_mesh_material_tests_shader_cache";
    config.shaderSourceRealDirectory = ::AE::Tests::RepositoryRoot() / "Engine/Runtime/RHI/Shader/built_in";
    config.shaderSourceMountPrefix = "shaders";
    return config;
}

TEST(EditorMeshMaterialTest, MaterialGoesOnTheShapeOrTheModelAndAnEmptyMeshRefusesIt) {
    Core::EngineCore engine(MakeConfig());
    engine.Init();
    ASSERT_TRUE(engine.Load());
    {
        Editor editor(engine.GetServices(), "ae_editor_mesh_material.aescene");
        editor.Init();
        Scene::IEntityManager& em = engine.GetServices().GetEntityManager();
        const Scene::Entity entity = editor.CreateDocumentSceneObject(Scene::Objects::SceneObjectKind::MeshInstance3D);
        ASSERT_NE(entity, Scene::kInvalidEntity);
        editor.SelectEntity(entity);
        Asset::IAssetDatabase& database = engine.GetServices().GetAssetDatabase();
        const Asset::AssetGuid material = database.Register("Skin.aemat");

        // Nothing to draw on yet: refused, the component stays valid.
        EXPECT_FALSE(editor.SetSelectedMeshMaterial(material));
        EXPECT_EQ(em.GetComponent<Scene::MeshComponent>(entity).materialGuid, Asset::kInvalidAssetGuid);

        // A built-in shape takes the material on the shape; the mesh reference stays valid and empty.
        ASSERT_TRUE(editor.SetSelectedMeshSource(Asset::AssetGuid{}, Scene::PrimitiveMeshKind::UVSphere));
        ASSERT_TRUE(editor.SetSelectedMeshMaterial(material));
        ASSERT_TRUE(em.HasComponent<Scene::PrimitiveMeshComponent>(entity));
        EXPECT_EQ(em.GetComponent<Scene::PrimitiveMeshComponent>(entity).materialGuid, material);
        EXPECT_EQ(em.GetComponent<Scene::MeshComponent>(entity).materialGuid, Asset::kInvalidAssetGuid);
        EXPECT_TRUE(Scene::IsMeshComponentValid(em.GetComponent<Scene::MeshComponent>(entity)));

        // Undo and redo restore it.
        ASSERT_TRUE(editor.Undo());
        EXPECT_EQ(em.GetComponent<Scene::PrimitiveMeshComponent>(entity).materialGuid, Asset::kInvalidAssetGuid);
        ASSERT_TRUE(editor.Redo());
        EXPECT_EQ(em.GetComponent<Scene::PrimitiveMeshComponent>(entity).materialGuid, material);

        // Clearing goes through the same slot.
        ASSERT_TRUE(editor.SetSelectedMeshMaterial(Asset::AssetGuid{}));
        EXPECT_EQ(em.GetComponent<Scene::PrimitiveMeshComponent>(entity).materialGuid, Asset::kInvalidAssetGuid);

        // A model takes it on the mesh component.
        const Asset::AssetGuid model = database.Register("Prop.aemodel");
        ASSERT_TRUE(editor.SetSelectedMeshSource(model, std::nullopt));
        ASSERT_TRUE(editor.SetSelectedMeshMaterial(material));
        EXPECT_EQ(em.GetComponent<Scene::MeshComponent>(entity).materialGuid, material);
        EXPECT_FALSE(em.HasComponent<Scene::PrimitiveMeshComponent>(entity));

        editor.Shutdown();
    }
    engine.Shutdown();
}

} // namespace
} // namespace AE::Editor::Tests
