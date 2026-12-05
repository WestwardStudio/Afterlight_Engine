// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// A game with no editor: the project holds a Pose Database the editor built, and the library finds it and gives it to
// the Pose Search node, which then plays the project's clips by their asset guid.

#include "animation_clip_asset.h"
#include "animation_external_node.h"
#include "animation_library_asset.h"
#include "asset_database.h"
#include "native_plugin_host.h"
#include "plugin_services_runtime.h"
#include "posedrive_database_builder.h"
#include "posedrive_document_io_support.h"
#include "posedrive_pose_search_node.h"
#include "project_file_index.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Support/test_scratch.h"

namespace AE::PoseDrive {
namespace {

Asset::AnimationClipAsset MakeWalk(const std::string& id, const float speed) {
    Asset::AnimationClipAsset clip;
    clip.clipId = id;
    clip.durationSeconds = 2.0;
    clip.conformed = true;
    clip.rest = {Asset::AnimationAssetRestBone{"Hips", -1, {0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}},
                 Asset::AnimationAssetRestBone{"LeftFoot", 0, {0.2F, -0.9F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};
    const Asset::AnimationAssetPose start{{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}};
    const Asset::AnimationAssetPose end{{0.0F, 1.0F, 2.0F * speed}, {}, {1.0F, 1.0F, 1.0F}};
    clip.bones = {Asset::AnimationAssetBoneTrack{"Hips", {{0.0, start}, {2.0, end}}}};
    return clip;
}

PoseSchema Schema() {
    PoseSchema schema;
    schema.id = "loading-schema";
    schema.sampleRate = 30.0F;
    schema.rootJoint = "Hips";
    FeatureChannel foot;
    foot.id = "foot";
    foot.kind = ChannelKind::JointPosition;
    foot.joint = "LeftFoot";
    FeatureChannel velocity;
    velocity.id = "velocity";
    velocity.kind = ChannelKind::RootVelocity;
    schema.channels = {foot, velocity};
    return schema;
}

TEST(PoseDriveRuntimeLoading, TheLibraryLoadsTheProjectsBuiltDatabaseForPoseSearchNodes) {
    if (!Native::IsAvailable()) {
        GTEST_SKIP() << "the Rust core is not in this build";
    }
    const std::filesystem::path root = ::AE::Tests::ScratchRoot() / "posedrive_runtime_loading";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "Animations");

    // A project: two clips and a library of them, registered with the engine's asset database.
    Asset::AssetDatabase database;
    std::map<std::uint64_t, std::filesystem::path> files;
    Asset::AnimationLibraryAsset library;
    library.libraryId = "moves";
    std::vector<std::uint64_t> clipGuids;
    for (int i = 0; i < 2; ++i) {
        const std::filesystem::path file = root / "Animations" / ("walk" + std::to_string(i) + ".aeanim");
        ASSERT_TRUE(Asset::SaveAnimationClipAsset(MakeWalk("walk" + std::to_string(i), 0.5F + static_cast<float>(i)), file));
        const Asset::AssetGuid guid = database.Register(file);
        ASSERT_NE(guid.value, 0U);
        files[guid.value] = file;
        clipGuids.push_back(guid.value);
        library.entries.push_back(Asset::AnimationLibraryEntry{guid, "Walk" + std::to_string(i)});
    }
    const std::filesystem::path libraryPath = root / "Animations" / "moves.aeanimlib";
    ASSERT_TRUE(Asset::SaveAnimationLibraryAsset(library, libraryPath));
    const Asset::AssetGuid libraryGuid = database.Register(libraryPath);
    files[libraryGuid.value] = libraryPath;

    // The editor's work: a Pose Database over that library, built beside its file.
    const std::filesystem::path assetPath = root / "Moves.aeposedb";
    const DocumentIo io = MakeIo(files);
    ASSERT_TRUE(CreateStarterPoseDatabase(io, assetPath));
    PoseDatabaseDocument document(io);
    ASSERT_TRUE(document.Open(assetPath).IsOk());
    document.EditSchema([](PoseSchema& schema) { schema = Schema(); });
    ASSERT_TRUE(document.SetAnimationLibrary(libraryGuid.value, libraryPath).IsOk());
    ASSERT_TRUE(document.Save().IsOk());
    Api::BuildRequest plan;
    ASSERT_TRUE(document.PrepareBuild(plan).IsOk());
    const auto job = Api::StartBuild(std::move(plan));
    ASSERT_NE(job, nullptr);
    job->Wait();
    Api::BuildReport report;
    ASSERT_TRUE(job->Finish(report));
    ASSERT_TRUE(report.ok) << report.message;

    Asset::ProjectFileIndex index(root);
    ASSERT_TRUE(index.Refresh(database));
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(PluginRuntime::RegisterRuntimePluginServices(services));
    PluginRuntime::BindProject(&index, &database);
    Plugins::NativePluginRegistry registry;
    Plugins::NativePluginHost host(registry, &services);
    const Plugins::NativePluginLoadResult loaded = host.Load(std::filesystem::path{AE_POSEDRIVE_LIBRARY_PATH});
    ASSERT_TRUE(loaded.IsLoaded()) << loaded.message;

    const auto type = Scene::AnimationExternalNodes().Find(std::string(kPoseSearchNodeType));
    ASSERT_NE(type, nullptr);
    Scene::AnimationGraphNode node;
    node.id = 1U;
    node.kind = Scene::AnimationGraphNodeKind::External;
    node.name = "Search";
    node.externalType = std::string(kPoseSearchNodeType);
    Scene::AnimationExternalParameter databaseId;
    databaseId.name = "database";
    databaseId.kind = Scene::AnimationExternalValueKind::Text;
    databaseId.text = "Moves";
    node.externalParameters = {databaseId};
    EXPECT_EQ(type->Validate(node), "");

    auto instance = type->Create(node);
    ASSERT_NE(instance, nullptr);
    std::vector<Scene::AnimationParameter> parameters;
    Scene::AnimationExternalContext context{node, parameters, 0.1F, Asset::AssetGuid{}, 0.0, false};
    const auto playback = instance->Step(context);
    ASSERT_TRUE(playback.has_value()) << instance->Explain();
    EXPECT_TRUE(playback->clip.value == clipGuids[0] || playback->clip.value == clipGuids[1])
        << "the node plays a clip of the project, by its asset guid";

    // A database that is not in the project stays missing.
    databaseId.text = "Nope";
    node.externalParameters = {databaseId};
    auto missing = type->Create(node);
    ASSERT_NE(missing, nullptr);
    Scene::AnimationExternalContext missingContext{node, parameters, 0.1F, Asset::AssetGuid{}, 0.0, false};
    EXPECT_FALSE(missing->Step(missingContext).has_value());
    EXPECT_NE(missing->Explain().find("not loaded"), std::string::npos) << missing->Explain();

    EXPECT_TRUE(host.Unload("ae.posedrive"));
    PluginRuntime::UnbindProject(&index);
    PluginRuntime::UnregisterRuntimePluginServices(services);
    std::filesystem::remove_all(root);
}

} // namespace
} // namespace AE::PoseDrive
