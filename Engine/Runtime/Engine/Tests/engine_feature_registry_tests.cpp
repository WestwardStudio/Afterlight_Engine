// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include "engine_feature_registry.h"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace AE::Core::Tests {
namespace {
class EngineFeatureRegistryTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "ae_feature_registry_tests";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "Animation");
    }
    void TearDown() override { std::filesystem::remove_all(root); }
    void Write(const std::filesystem::path& path, const std::string& json) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << json;
    }
    std::filesystem::path root;
};

TEST_F(EngineFeatureRegistryTest, DiscoversFeatureManifestsAndResolvesDependencies) {
    Write(root / "Core.feature",
          R"({"schemaVersion":1,"id":"ae.feature.core","displayName":"Core","version":"1.0.0"})");
    Write(root / "Animation" / "Animation.feature",
          R"({"schemaVersion":1,"id":"ae.feature.animation","displayName":"Animation","version":"1.2.0","enabledByDefault":false,"dependencies":["ae.feature.core"],"requiredPlugins":["ae.posedrive"],"platforms":["android","windows","linux"]})");
    EngineFeatureRegistry registry;
    registry.Discover(root, "android");
    ASSERT_EQ(registry.Features().size(), 2U);
    const EngineFeatureInfo* animation = registry.Find("ae.feature.animation");
    ASSERT_NE(animation, nullptr);
    EXPECT_FALSE(animation->enabled);
    EXPECT_EQ(animation->requiredPlugins, (std::vector<std::string>{"ae.posedrive"}));
    EXPECT_EQ(registry.PlanEnable("ae.feature.animation"),
              (std::vector<std::string>{"ae.feature.animation"}));
    EXPECT_TRUE(registry.SetEnabled("ae.feature.core", false));
    EXPECT_FALSE(registry.Find("ae.feature.core")->enabled);
}

TEST_F(EngineFeatureRegistryTest, RejectsInvalidAndDuplicateFeatureIds) {
    Write(root / "bad.feature",
          R"({"schemaVersion":1,"id":"Bad ID","displayName":"Bad","version":"1.0.0"})");
    Write(root / "first.feature",
          R"({"schemaVersion":1,"id":"ae.feature.duplicate","displayName":"First","version":"1.0.0"})");
    Write(root / "second.feature",
          R"({"schemaVersion":1,"id":"ae.feature.duplicate","displayName":"Second","version":"1.0.0"})");
    EngineFeatureRegistry registry;
    registry.Discover(root, "linux");
    ASSERT_EQ(registry.Features().size(), 1U);
    EXPECT_EQ(registry.Features().front().displayName, "First");
}
} // namespace
} // namespace AE::Core::Tests
