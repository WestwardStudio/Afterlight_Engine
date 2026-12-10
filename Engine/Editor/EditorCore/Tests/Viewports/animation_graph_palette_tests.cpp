// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "Support/test_scratch.h"
#include "anim_graph/editor_anim_graph_panel.h"
#include "animation_external_node.h"
#include "editor.h"
#include "engine_core.h"

namespace AE::Editor {
namespace {

TEST(EditorTest, AnimationAddNodePaletteRefreshesWhenPluginTypesChange) {
    struct TestNode final : Scene::IAnimationExternalNodeType {
        std::string_view TypeName() const noexcept override { return "palette_test.dynamic_node"; }
        std::string Validate(const Scene::AnimationGraphNode&) const override { return {}; }
        std::unique_ptr<Scene::IAnimationExternalNodeInstance> Create(const Scene::AnimationGraphNode&) const override {
            return {};
        }
        std::vector<Scene::AnimationExternalField> Fields(const Scene::AnimationGraphNode&) const override {
            Scene::AnimationExternalField field;
            field.name = "setting";
            return {std::move(field)};
        }
    };
    const auto scratch = ::AE::Tests::MakeTestCaseDirectory("animation_add_node_palette");
    Core::EngineConfig config{};
    config.headless = true;
    config.logFilePath = scratch / "editor.log";
    config.settingsFilePath = scratch / "settings.json";
    config.projectSettingsFilePath = scratch / "project.json";
    config.inputMapFilePath = scratch / "input.json";
    config.assetDatabaseFilePath = scratch / "assets.json";
    config.saveDirectoryPath = scratch / "saves";
    config.shaderCachePath = scratch / "shaders";
    Core::EngineCore engine(config);
    engine.Init();
    ASSERT_TRUE(engine.Load());
    {
        Editor editor(engine.GetServices(), scratch / "scene.asset");
        EditorAnimGraphPanel panel(editor);
        const auto root = panel.Build();
        auto findGraph = [](auto&& self, prism::Widget& widget) -> prism::BlueprintGraph* {
            if (auto* graph = dynamic_cast<prism::BlueprintGraph*>(&widget); graph != nullptr) {
                return graph;
            }
            for (const auto& child : widget.children()) {
                if (auto* graph = self(self, *child); graph != nullptr) {
                    return graph;
                }
            }
            return nullptr;
        };
        const auto* graph = findGraph(findGraph, *root);
        ASSERT_NE(graph, nullptr);
        const auto pluginNodeCount = [&] {
            return std::ranges::count_if(graph->nodeLibrary(), [](const auto& spec) {
                return spec.keywords.find("palette_test.dynamic_node") != std::string::npos;
            });
        };
        EXPECT_EQ(pluginNodeCount(), 0);
        auto& registry = Scene::AnimationExternalNodes();
        ASSERT_TRUE(registry.Register(std::make_shared<TestNode>()));
        panel.Refresh(0.0, true);
        EXPECT_EQ(pluginNodeCount(), 1);
        panel.Refresh(0.0, true);
        EXPECT_EQ(pluginNodeCount(), 1) << "refresh must not duplicate the entry";
        EXPECT_TRUE(registry.Unregister("palette_test.dynamic_node"));
        panel.Refresh(0.0, true);
        EXPECT_EQ(pluginNodeCount(), 0);
    }
    engine.Shutdown();
}

} // namespace
} // namespace AE::Editor
