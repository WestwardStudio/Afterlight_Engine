// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pose_search_node.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "animation_external_node.h"
#include "animation_graph_component.h"
#include "native_plugin_host.h"
#include "plugin_services_runtime.h"

namespace AE::PoseDrive {
namespace {

// PoseDrive's identity: what plugin.json and the library's descriptor both say.
constexpr std::string_view kPluginId = "ae.posedrive";
constexpr std::string_view kPluginDisplayName = "PoseDrive";
constexpr Plugins::NativePluginVersion kPluginVersion{0U, 1U, 0U};

// The plugin root, found from this file: <root>/Tests/posedrive_plugin_tests.cpp.
std::filesystem::path PluginRoot() {
    return std::filesystem::path(__FILE__).parent_path().parent_path();
}

TEST(PoseDrivePluginTest, PluginJsonAgreesWithTheCodeIdentity) {
    const std::filesystem::path manifestPath = PluginRoot() / "plugin.json";
    std::ifstream stream(manifestPath);
    ASSERT_TRUE(stream.good()) << "No plugin.json at " << manifestPath.string();
    const nlohmann::json json = nlohmann::json::parse(stream, nullptr, /*allow_exceptions=*/false);
    ASSERT_TRUE(json.is_object());

    EXPECT_EQ(json.value("id", ""), std::string(kPluginId));
    EXPECT_EQ(json.value("displayName", ""), std::string(kPluginDisplayName));
    EXPECT_EQ(json.value("category", ""), "Animation");
    const std::string version = std::to_string(kPluginVersion.major) + "." + std::to_string(kPluginVersion.minor) +
                                "." + std::to_string(kPluginVersion.patch);
    EXPECT_EQ(json.value("version", ""), version);
}

} // namespace
TEST(PoseDrivePluginTest, TheShippedLibraryLoadsThroughTheHostAndUnloads) {
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(PluginRuntime::RegisterRuntimePluginServices(services));
    Plugins::NativePluginRegistry registry;
    Plugins::NativePluginHost host(registry, &services);
    const Plugins::NativePluginLoadResult loaded = host.Load(std::filesystem::path{AE_POSEDRIVE_LIBRARY_PATH});
    ASSERT_TRUE(loaded.IsLoaded()) << loaded.message;
    EXPECT_NE(registry.FindManifest(kPluginId), nullptr);

    // Its Pose Search node is a type of the engine's graph now, and answers for its settings.
    const auto type = Scene::AnimationExternalNodes().Find(std::string(kPoseSearchNodeType));
    ASSERT_NE(type, nullptr);
    Scene::AnimationGraphNode node;
    node.id = 1U;
    node.kind = Scene::AnimationGraphNodeKind::External;
    node.name = "Search";
    node.externalType = std::string(kPoseSearchNodeType);
    EXPECT_NE(type->Validate(node).find("database"), std::string::npos) << "a node needs its database setting";
    Scene::AnimationExternalParameter database;
    database.name = "database";
    database.kind = Scene::AnimationExternalValueKind::Text;
    database.text = "moves";
    node.externalParameters = {database};
    EXPECT_EQ(type->Validate(node), "") << "a database that is not loaded yet is not an error";

    auto instance = type->Create(node);
    ASSERT_NE(instance, nullptr);
    std::vector<Scene::AnimationParameter> parameters;
    Scene::AnimationExternalContext context{node, parameters, 0.1F, Asset::AssetGuid{}, 0.0, false};
    EXPECT_FALSE(instance->Step(context).has_value()) << "nothing to search until a database is loaded";
    EXPECT_NE(instance->Explain().find("no database"), std::string::npos) << instance->Explain();

    // The traversal node is a type of its own: it cannot work without a rule set, and with one it only needs the probe.
    const auto traversalType = Scene::AnimationExternalNodes().Find(std::string(kTraversalNodeType));
    ASSERT_NE(traversalType, nullptr);
    Scene::AnimationGraphNode traversalNode = node;
    traversalNode.externalType = std::string(kTraversalNodeType);
    EXPECT_NE(traversalType->Validate(traversalNode).find("traversal.only"), std::string::npos);
    Scene::AnimationExternalParameter rules;
    rules.name = "traversal.rules";
    rules.kind = Scene::AnimationExternalValueKind::Text;
    rules.text = "course";
    traversalNode.externalParameters = {database, rules};
    EXPECT_NE(traversalType->Validate(traversalNode).find("probe.position"), std::string::npos);
    Scene::AnimationExternalParameter probe;
    probe.name = "probe.position";
    probe.kind = Scene::AnimationExternalValueKind::Text;
    probe.text = "me";
    traversalNode.externalParameters = {database, rules, probe};
    EXPECT_EQ(traversalType->Validate(traversalNode), "");

    EXPECT_TRUE(host.Unload(std::string(kPluginId)));
    EXPECT_EQ(Scene::AnimationExternalNodes().Find(std::string(kPoseSearchNodeType)), nullptr);
    EXPECT_EQ(Scene::AnimationExternalNodes().Find(std::string(kTraversalNodeType)), nullptr);
    EXPECT_FALSE(instance->Step(context).has_value()) << "the shell of an unloaded plugin does nothing";
}

} // namespace AE::PoseDrive
