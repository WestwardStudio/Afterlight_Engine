// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include <filesystem>
#include <fstream>
#include <string>
#include <gtest/gtest.h>
#include "Support/test_scratch.h"
#include "animation_clip_asset.h"
#include "animation_clip_compression.h"
#include "ae_file_envelope.h"
#include "engine_core.h"
#include "editor.h"

namespace AE::Editor::Tests {
TEST(EditorTest, ImportExternalFiles_NativeAnimationDropDoesNotCopyFbx) {
    const auto scratch = ::AE::Tests::ScratchPath("native_animation_editor");
    const auto content = scratch / "Content";
    const auto downloads = scratch / "Downloads";
    ASSERT_TRUE(std::filesystem::create_directories(content));
    ASSERT_TRUE(std::filesystem::create_directories(downloads));
    const auto source = downloads / "stride.fbx";
    const std::string fixture = R"(; FBX 7.4.0 project file
FBXHeaderExtension:  {
    FBXHeaderVersion: 1003
    FBXVersion: 7400
}
GlobalSettings:  {
    Version: 1000
    Properties70:  {
        P: "UpAxis", "int", "Integer", "",2
        P: "UpAxisSign", "int", "Integer", "",1
        P: "FrontAxis", "int", "Integer", "",1
        P: "FrontAxisSign", "int", "Integer", "",-1
        P: "CoordAxis", "int", "Integer", "",0
        P: "CoordAxisSign", "int", "Integer", "",1
        P: "UnitScaleFactor", "double", "Number", "",1
    }
}
Objects:  {
    Model: 3000, "Model::Hips", "LimbNode" {
        Version: 232
    }
    NodeAttribute: 3100, "NodeAttribute::Hips", "LimbNode" {
        TypeFlags: "Skeleton"
    }
    AnimationStack: 5000, "AnimStack::Strafe", "" {
        Properties70:  {
            P: "LocalStart", "KTime", "Time", "",0
            P: "LocalStop", "KTime", "Time", "",46186158000
        }
    }
    AnimationLayer: 5100, "AnimLayer::Base", "" {
    }
}
Connections:  {
    C: "OO",5100,5000
    C: "OO",3100,3000
    C: "OO",3000,0
}
)";
    { std::ofstream out(source, std::ios::binary); ASSERT_TRUE(out.is_open()); out << fixture; }
    Core::EngineConfig config{};
    config.headless = true;
    config.logFilePath = scratch / "native-editor.log";
    config.settingsFilePath = scratch / "settings.json";
    config.projectSettingsFilePath = scratch / "project-settings.json";
    config.inputMapFilePath = scratch / "input-map.json";
    config.saveDirectoryPath = scratch / "Saves";
    config.shaderCachePath = scratch / "ShaderCache";
    config.shaderSourceRealDirectory = ::AE::Tests::RepositoryRoot() / "Engine/Runtime/RHI/Shader/built_in";
    config.shaderSourceMountPrefix = "shaders";
    config.projectContentRoot = content;
    config.projectRootDirectory = scratch;
    config.assetDatabaseFilePath = scratch / "catalog.json";
    Core::EngineCore engine(config);
    engine.Init();
    ASSERT_TRUE(engine.Load());
    {
        Editor editor(engine.GetServices(), scratch / "main.aescene", 16U, &engine);
        editor.Init();
        editor.Tick();
        ASSERT_TRUE(editor.ImportExternalFiles({source}, content));
        EXPECT_FALSE(std::filesystem::exists(content / "stride.fbx"));
        EXPECT_FALSE(std::filesystem::exists(content / "stride.arig"));
        EXPECT_EQ(std::filesystem::file_size(source), fixture.size());
        Asset::AnimationClipAsset clip;
        ASSERT_TRUE(Asset::LoadAnimationClipAsset(content / "stride.acast", clip));
        EXPECT_DOUBLE_EQ(clip.durationSeconds, 1.0);
        EXPECT_TRUE(clip.IsSkeletal());
        EXPECT_FALSE(editor.ImportExternalFiles({source}, content)); // refuses to overwrite existing native asset
        EXPECT_EQ(std::filesystem::file_size(source), fixture.size());
        // Default folder import used to copy all raw files first, bypassing native-only mode.
        const auto folder = downloads / "Locomotion";
        ASSERT_TRUE(std::filesystem::create_directories(folder / "Walk"));
        ASSERT_TRUE(std::filesystem::copy_file(source, folder / "Walk" / "walk.fbx"));
        ASSERT_TRUE(std::filesystem::copy_file(source, folder / "idle.fbx"));
        const auto direct = downloads / "run.fbx";
        ASSERT_TRUE(std::filesystem::copy_file(source, direct));
        // A folder selected in a mixed batch must not disable direct-file native import either.
        ASSERT_TRUE(editor.ImportExternalFiles({folder, direct}, content));
        for (const auto& path : {content / "Locomotion" / "Walk" / "walk.acast",
                                 content / "Locomotion" / "idle.acast", content / "run.acast"}) {
            auto raw = path;
            raw.replace_extension(".fbx");
            EXPECT_FALSE(std::filesystem::exists(raw));
            const auto payload = Asset::ReadAeFile(path);
            ASSERT_TRUE(payload.has_value());
            EXPECT_TRUE(Asset::IsCookedAnimationPayload(payload->second));
        }
        EXPECT_TRUE(std::filesystem::is_regular_file(folder / "Walk" / "walk.fbx"));
        EXPECT_TRUE(std::filesystem::is_regular_file(folder / "idle.fbx"));
        EXPECT_TRUE(std::filesystem::is_regular_file(direct));

        // Explicit authoring path still keeps source and generates compact ACast, not JSON.
        const auto keep = downloads / "Keep";
        ASSERT_TRUE(std::filesystem::create_directories(keep));
        ASSERT_TRUE(std::filesystem::copy_file(source, keep / "keep.fbx"));
        ASSERT_TRUE(editor.ImportExternalFiles({keep}, content, false, true));
        const auto keptRaw = content / "Keep" / "keep.fbx";
        ASSERT_TRUE(std::filesystem::is_regular_file(keptRaw));
        static_cast<void>(editor.ImportModelAnimations(keptRaw));
        const auto keptNative = content / "Keep" / "keep.acast";
        const auto keptPayload = Asset::ReadAeFile(keptNative);
        ASSERT_TRUE(keptPayload.has_value());
        EXPECT_TRUE(Asset::IsCookedAnimationPayload(keptPayload->second));
        editor.Shutdown();
    }
    engine.Shutdown();
}

} // namespace AE::Editor::Tests
