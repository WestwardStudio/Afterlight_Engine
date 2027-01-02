// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "../Internal/plugin_services_internal.h"
#include "ae_level_diff.h"
#include "ae_level_assets.h"
#include "ae_outliner_search.h"
#include "editor_outliner_search.h"
#include "native_plugin_host.h"
#include "plugin_host_context.h"
#include "plugin_services_editor.h"
#include "editor.h"
#include "engine_core.h"
#include "animation_graph_component.h"
#include "animation_external_node.h"
#include "skeleton_3d.h"
#include "name_component.h"
#include "Support/test_scratch.h"
#include "prism/Controls.h"
#include "prism/Menu.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <chrono>
#include <thread>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PluginServices::Tests {
namespace {

const std::filesystem::path kWindowsPluginPath{AE_TEST_PLUGIN_WINDOWS_PATH};

struct ReportService final {
    AeServiceHeader header{sizeof(ReportService), 1U};
    void (*note)(const char* what) = nullptr;
};

std::vector<std::string>& Notes() {
    static std::vector<std::string> notes;
    return notes;
}

ReportService& Report() {
    static ReportService report{{sizeof(ReportService), 1U}, [](const char* what) { Notes().emplace_back(what); }};
    return report;
}

bool Noted(const std::string& line) {
    return std::ranges::find(Notes(), line) != Notes().end();
}

TEST(PluginWindowsService, OutlinerSearchIsExclusiveCapabilityGatedAndRemovedOnUnload) {
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterEditorPluginServices(services));
    const auto entry = services.Find(AE_SERVICE_OUTLINER_SEARCH);
    const auto* search = static_cast<const AeOutlinerSearchService*>(entry.table);
    ASSERT_NE(search, nullptr);
    EXPECT_EQ(search->header.version, 1U);
    EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_EDITOR_OUTLINER_SEARCH);
    Plugins::PluginHostContext owner("ae.find", {AE_CAPABILITY_EDITOR_OUTLINER_SEARCH}, &services, nullptr);
    Plugins::PluginHostContext denied("ae.no", {}, &services, nullptr);
    const auto install = [&](const AeHost* host) {
        return search->registerMatcher(host, "Find", "Search", "Help",
            [](const char*, const char*, const char*, const char*, const char* const*, uint32_t) -> int32_t {
                return 1;
            });
    };
    EXPECT_EQ(install(denied.Host()), AE_ERR_DENIED);
    EXPECT_EQ(search->registerMatcher(owner.Host(), "Find", "", "", nullptr), AE_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(install(owner.Host()), AE_OK);
    EXPECT_EQ(install(owner.Host()), AE_ERR_BUSY);
    EXPECT_EQ(Editor::OutlinerSearch().title, "Find");
    owner.RunUnload();
    EXPECT_EQ(Editor::OutlinerSearch().matches, nullptr);
    EXPECT_EQ(install(owner.Host()), AE_ERR_SHUTTING_DOWN);
    UnregisterEditorPluginServices(services);
    EXPECT_EQ(services.Find(AE_SERVICE_OUTLINER_SEARCH).table, nullptr);
}

TEST(PluginWindowsService, LevelCameraIsCapabilityGatedAndUnregistered) {
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterEditorPluginServices(services));
    const auto entry = services.Find(AE_SERVICE_LEVEL_CAMERA);
    const auto* camera = static_cast<const AeLevelCameraService*>(entry.table);
    ASSERT_NE(camera, nullptr);
    EXPECT_EQ(camera->header.version, AE_LEVEL_CAMERA_INTERFACE);
    EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_EDITOR_LEVEL_CAMERA);
    AeLevelCamera view{};
    view.structSize = sizeof(view);
    EXPECT_EQ(camera->capture(nullptr, &view), AE_ERR_DENIED);
    EXPECT_EQ(camera->restore(nullptr, &view), AE_ERR_DENIED);
    UnregisterEditorPluginServices(services);
    EXPECT_EQ(services.Find(AE_SERVICE_LEVEL_CAMERA).table, nullptr);
}

TEST(PluginWindowsService, LevelAssetInspectionIsCapabilityGatedAndUnregistered) {
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterEditorPluginServices(services));
    const auto entry = services.Find(AE_SERVICE_LEVEL_ASSETS);
    const auto* inspection = static_cast<const AeLevelAssetsService*>(entry.table);
    EXPECT_NE(inspection, nullptr);
    EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_EDITOR_LEVEL_ASSETS);
    if (inspection != nullptr) {
        Plugins::PluginHostContext denied("ae.assetdoctor", {AE_CAPABILITY_EDITOR_ASSET_DOCTOR}, &services, nullptr);
        Plugins::PluginHostContext allowed("ae.scenebudget", {AE_CAPABILITY_EDITOR_LEVEL_ASSETS}, &services, nullptr);
        std::uint64_t scan = 0;
        AeLevelAssetReport report{};
        report.structSize = sizeof(report);
        EXPECT_EQ(inspection->header.version, 1U);
        EXPECT_EQ(inspection->begin(denied.Host(), &scan), AE_ERR_DENIED);
        EXPECT_EQ(inspection->poll(denied.Host(), scan, &report, nullptr, 0U), AE_ERR_DENIED);
        EXPECT_EQ(inspection->cancel(denied.Host(), scan), AE_ERR_DENIED);
        EXPECT_EQ(inspection->selectOwner(denied.Host(), scan, 0U), AE_ERR_DENIED);
        allowed.RunUnload();
        EXPECT_EQ(inspection->begin(allowed.Host(), &scan), AE_ERR_SHUTTING_DOWN);
        EXPECT_EQ(scan, 0U);
    }
    UnregisterEditorPluginServices(services);
    EXPECT_EQ(services.Find(AE_SERVICE_LEVEL_ASSETS).table, nullptr);
}

TEST(PluginWindowsService, RegistersAndUnregistersTheVersionedLevelDiffService) {
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterEditorPluginServices(services));
    const auto entry = services.Find(AE_SERVICE_LEVEL_DIFF);
    const auto* levelDiff = static_cast<const AeLevelDiffService*>(entry.table);
    EXPECT_NE(levelDiff, nullptr);
    if (levelDiff) {
        EXPECT_EQ(levelDiff->header.version, AE_LEVEL_DIFF_INTERFACE);
        EXPECT_EQ(levelDiff->state(nullptr, nullptr), AE_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(levelDiff->compare(nullptr), AE_ERR_DENIED);
    }
    EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_EDITOR_LEVEL_DIFF);
    UnregisterEditorPluginServices(services);
    EXPECT_EQ(services.Find(AE_SERVICE_LEVEL_DIFF).table, nullptr);
}

TEST(PluginWindowsService, APluginOpensEntityTabsAndMenuEntriesAndTheyGoWithIt) {
    Notes().clear();
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(services.Register("ae.report.v1", &Report()));
    ASSERT_TRUE(RegisterEditorPluginServices(services));
    Plugins::NativePluginRegistry registry;
    Plugins::NativePluginHost host(registry, &services);
    const Plugins::NativePluginLoadResult loaded = host.Load(kWindowsPluginPath);
    ASSERT_TRUE(loaded.IsLoaded()) << loaded.message;

    EXPECT_TRUE(Noted("no body: refused"));
    EXPECT_TRUE(Noted("sessions: ok"));
    EXPECT_TRUE(Noted("sessions again: busy"));
    EXPECT_TRUE(Noted("menu: ok"));
    EXPECT_EQ(prism::MenuExtensions::global().topLevelMenus(), (std::vector<std::string>{"Tools"}));

    // An Entity Editor opens: the plugin hears of it, sets its slot and adds a tab (twice with one id: one tab).
    Notes().clear();
    const auto session = MakePluginEntitySession("ae.test-windows", "/p/a.aeentity", nullptr);
    ASSERT_NE(session, nullptr);
    EXPECT_TRUE(Noted("entity opened /p/a.aeentity"));
    EXPECT_TRUE(Noted("same id, same tab"));
    auto* slot = dynamic_cast<prism::Button*>(session->SlotWidget().get());
    ASSERT_NE(slot, nullptr);
    EXPECT_EQ(slot->text(), "Slot");
    const auto tabs = session->Workspaces();
    ASSERT_EQ(tabs.size(), 1U);
    EXPECT_EQ(tabs[0]->Id(), "tab-1");
    EXPECT_EQ(tabs[0]->Name(), "Fixture Tab");
    EXPECT_TRUE(tabs[0]->Dirty());
    EXPECT_NE(tabs[0]->Root(), nullptr);
    EXPECT_EQ(session->TakeActivation(), tabs[0]);
    EXPECT_EQ(session->TakeActivation(), nullptr);

    Notes().clear();
    tabs[0]->Update(1, true);
    tabs[0]->Save();
    EXPECT_EQ(Notes(), (std::vector<std::string>{"workspace frame shown", "workspace save"}));
    tabs[0]->RequestClose();
    EXPECT_TRUE(tabs[0]->Closed()) << "no close callback: the tab closes";
    EXPECT_TRUE(session->Workspaces().empty());

    EXPECT_EQ(MakePluginEntitySession("ae.other", "/p/a.aeentity", nullptr), nullptr);

    Notes().clear();
    host.UnloadAll();
    EXPECT_EQ(MakePluginEntitySession("ae.test-windows", "/p/b.aeentity", nullptr), nullptr) << "gone with the plugin";
    EXPECT_TRUE(tabs[0]->Closed());
    EXPECT_FALSE(Noted("entity closed")) << "the unloaded plugin is not called again";
    EXPECT_EQ(prism::MenuExtensions::global().size(), 0U) << "the menu entry goes with the plugin";
    UnregisterEditorPluginServices(services);
}

TEST(PluginRenderDiagnosticsService, RegistersCapabilityAndDeniesUndeclaredCallers) {
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterEditorPluginServices(services));
    const Plugins::PluginServiceEntry entry = services.Find(AE_SERVICE_RENDER_DIAGNOSTICS);
    const auto* table = static_cast<const AeRenderDiagnosticsService*>(entry.table);
    EXPECT_NE(table, nullptr);
    if (table != nullptr) {
        EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_EDITOR_RENDER_DIAGNOSTICS);
        EXPECT_EQ(table->header.version, 1U);
        EXPECT_EQ(table->header.structSize, sizeof(AeRenderDiagnosticsService));

        Plugins::PluginHostContext denied("ae.test-denied", {}, &services, nullptr);
        EXPECT_EQ(denied.Host()->getService(denied.Host(), AE_SERVICE_RENDER_DIAGNOSTICS), nullptr);
        AeLevelRenderSnapshot snapshot{};
        snapshot.structSize = sizeof(snapshot);
        snapshot.width = 123U;
        EXPECT_EQ(table->readLevelViewport(denied.Host(), &snapshot), AE_ERR_DENIED);
        EXPECT_EQ(snapshot.width, 123U);

        Plugins::PluginHostContext allowed("ae.test-allowed", {AE_CAPABILITY_EDITOR_RENDER_DIAGNOSTICS},
                                           &services, nullptr);
        EXPECT_EQ(allowed.Host()->getService(allowed.Host(), AE_SERVICE_RENDER_DIAGNOSTICS), table);
    }
    UnregisterEditorPluginServices(services);
    EXPECT_EQ(services.Find(AE_SERVICE_RENDER_DIAGNOSTICS).table, nullptr);
}

TEST(PluginViewportService, IsRegisteredWithItsCapabilityAndMakesNoViewWithoutAnEditor) {
    BindEditor(nullptr);
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterEditorPluginServices(services));
    const Plugins::PluginServiceEntry entry = services.Find(AE_SERVICE_VIEWPORT);
    ASSERT_NE(entry.table, nullptr);
    EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_EDITOR_VIEWPORT);
    const auto* table = static_cast<const AeViewportService*>(entry.table);
    EXPECT_EQ(table->createView(nullptr), 0U) << "not a plugin's host table";
    EXPECT_EQ(table->header.version, 5U);
    EXPECT_EQ(table->header.structSize, sizeof(AeViewportService));
    ASSERT_NE(table->setReplayTrajectories, nullptr);
    EXPECT_EQ(table->setReplayTrajectories(nullptr, 0U, nullptr, 0U, 0), AE_ERR_NOT_FOUND);
    ASSERT_NE(table->setLines, nullptr);
    EXPECT_EQ(table->setLines(nullptr, 0U, nullptr, 0U), AE_ERR_NOT_FOUND);
    ASSERT_NE(table->startReplay, nullptr);
    EXPECT_EQ(table->startReplay(nullptr, 0U, 0U, 0U, nullptr, nullptr), AE_ERR_NOT_FOUND);
    EXPECT_EQ(table->stopReplay(nullptr, 0U), AE_ERR_NOT_FOUND);
    AeViewportReplayInfo replay{};
    EXPECT_EQ(table->showReplay(nullptr, 0U, 0U, &replay), AE_ERR_NOT_FOUND);
    UnregisterEditorPluginServices(services);
}


TEST(PluginViewportService, ReplayPublishesOnlyTheLastCompletedLevelPlayTake) {
    const auto scratch = ::AE::Tests::MakeTestCaseDirectory("completed_pose_replay");
    Core::EngineConfig config{};
    config.headless = true;
    config.projectContentRoot = scratch / "Content";
    std::filesystem::create_directories(config.projectContentRoot);
    config.assetDatabaseFilePath = scratch / "assets.aeassetdb";
    config.logFilePath = scratch / "editor.log";
    config.settingsFilePath = scratch / "settings.json";
    config.projectSettingsFilePath = scratch / "project_settings.json";
    config.inputMapFilePath = scratch / "input_map.json";
    config.saveDirectoryPath = scratch / "saves";
    config.shaderCachePath = scratch / "shader_cache";
    config.shaderSourceRealDirectory = ::AE::Tests::RepositoryRoot() / "Engine/Runtime/RHI/Shader/built_in";
    config.shaderSourceMountPrefix = "shaders";
    Core::EngineCore engine(config);
    engine.Init();
    ASSERT_TRUE(engine.Load());
    {
        Editor::Editor editor(engine.GetServices(), config.projectContentRoot / "main.aescene", 16U, &engine);
        editor.SetDocumentSceneFactory([&engine] { return engine.CreateDocumentScene(); });
        editor.Init();
        Plugins::PluginServiceRegistry registry;
        ASSERT_TRUE(RegisterEditorPluginServices(registry));
        BindEditor(&editor, scratch);
        struct Cleanup final {
            Plugins::PluginServiceRegistry& registry;
            Editor::Editor& editor;
            ~Cleanup() {
                BindEditor(nullptr);
                UnregisterEditorPluginServices(registry);
                editor.Shutdown();
            }
        } cleanup{registry, editor};
        Plugins::PluginHostContext owner("test.completed-replay",
            {AE_CAPABILITY_EDITOR_UI, AE_CAPABILITY_EDITOR_VIEWPORT}, &registry, nullptr);
        const auto* host = owner.Host();
        const auto* api = static_cast<const AeViewportService*>(host->getService(host, AE_SERVICE_VIEWPORT));
        ASSERT_NE(api, nullptr);
        ASSERT_GE(api->header.version, 5U);
        auto& entities = engine.GetServices().GetEntityManager();
        const auto rig = editor.CreateDocumentSceneObject(Scene::Objects::SceneObjectKind::Object3D);
        ASSERT_NE(rig, Scene::kInvalidEntity);
        Scene::Skeleton3DComponent skeleton;
        skeleton.bones = {Scene::SkeletonBone{"custom_root", -1, {}, {}, {1,1,1}}};
        entities.AddComponent<Scene::Skeleton3DComponent>(rig, skeleton);
        const auto graphOwner = editor.CreateDocumentSceneObject(Scene::Objects::SceneObjectKind::Object3D);
        ASSERT_NE(graphOwner, Scene::kInvalidEntity);
        editor.SelectEntity(graphOwner);
        ASSERT_TRUE(editor.SetSelectedEntityName("Replay graph"));
        entities.AddComponent<Scene::AnimationGraphComponent>(graphOwner, Scene::AnimationGraphComponent{});
        Scene::AnimationDriverComponent mixer;
        mixer.target = rig;
        entities.AddComponent<Scene::AnimationDriverComponent>(graphOwner, mixer);
        ASSERT_TRUE(editor.SaveScene());

        const AeWidget view = api->createView(host);
        ASSERT_NE(view, 0U);
        std::vector<std::uint64_t> callbacks;
        const auto begin = [&](Scene::Entity graph) {
            return api->startReplay(host, view, graph.index, graph.generation,
                [](void* p, std::uint64_t ordinal, double) {
                    static_cast<std::vector<std::uint64_t>*>(p)->push_back(ordinal);
                }, &callbacks);
        };
        const auto findOwner = [&]() {
            Scene::Entity found = Scene::kInvalidEntity;
            entities.ForEach<Scene::NameComponent, Scene::AnimationGraphComponent>(
                [&](Scene::Entity e, const Scene::NameComponent& name, const auto&) {
                    if (name.name == "Replay graph") found = e;
                });
            return found;
        };
        const auto frame = [&](std::uint64_t rendered) {
            engine.GetServices().GetSceneGraph().Update(entities);
            CapturePluginReplayFrame(editor, rendered, 0.1 * static_cast<double>(rendered));
        };
        const auto show = [&](std::uint64_t ordinal, std::uint64_t expectedFrame, std::uint64_t newest) {
            AeViewportReplayInfo info{};
            EXPECT_EQ(api->showReplay(host, view, ordinal, &info), AE_OK);
            EXPECT_EQ(info.renderedFrame, expectedFrame);
            EXPECT_EQ(info.newest, newest);
            EXPECT_EQ(info.recording, 0);
        };

        ASSERT_TRUE(editor.EnterPlayMode());
        const auto generationA = editor.GetPlaySessionGeneration();
        ASSERT_EQ(begin(findOwner()), AE_OK);
        frame(10); frame(11);
        AeViewportReplayInfo none{};
        EXPECT_EQ(api->showReplay(host, view, 0, &none), AE_ERR_NOT_FOUND)
            << "an unfinished first take is not the Full Replay source";
        ASSERT_TRUE(editor.PausePlayMode());
        frame(12);
        EXPECT_EQ(callbacks.size(), 2U);
        EXPECT_EQ(editor.GetPlaySessionGeneration(), generationA);
        ASSERT_TRUE(editor.ResumePlayMode());
        frame(13);
        ASSERT_EQ(callbacks.size(), 3U);
        ASSERT_TRUE(editor.StopPlayMode());
        // No post-render tick is required for a stopped capture to become readable.
        show(0, 13, 3);
        show(1, 10, 3);
        frame(100); // edit mode: unrelated authoring/preview cannot append
        show(0, 13, 3);

        // Also exercise the actual isolated Entity Editor Simulate path. It
        // must evaluate a graph for preview without impersonating a Level Play
        // owner, even if that world reuses a numeric entity index/generation.
        struct PreviewProof final {
            std::size_t steps = 0;
            bool sawLiveOwner = false;
        };
        class PreviewWitness final : public Scene::IAnimationExternalNodeType {
            struct Instance final : Scene::IAnimationExternalNodeInstance {
                explicit Instance(PreviewProof& witness) : proof(witness) {}
                std::unique_ptr<Scene::IAnimationExternalInstance> Clone() const override {
                    return std::make_unique<Instance>(proof);
                }
                std::optional<Scene::AnimationExternalPlayback> Step(const Scene::AnimationExternalContext& c) override {
                    ++proof.steps;
                    proof.sawLiveOwner |= c.liveOwner != Scene::kInvalidEntity;
                    return std::nullopt;
                }
                PreviewProof& proof;
            };
        public:
            explicit PreviewWitness(PreviewProof& witness) : proof(witness) {}
            std::string_view TypeName() const noexcept override { return "test.preview-replay-witness"; }
            std::string Validate(const Scene::AnimationGraphNode&) const override { return {}; }
            std::unique_ptr<Scene::IAnimationExternalNodeInstance> Create(const Scene::AnimationGraphNode&) const override {
                return std::make_unique<Instance>(proof);
            }
            PreviewProof& proof;
        };
        PreviewProof proof;
        ASSERT_TRUE(Scene::AnimationExternalNodes().Register(std::make_shared<PreviewWitness>(proof)));
        struct RemoveWitness final {
            ~RemoveWitness() { Scene::AnimationExternalNodes().Unregister("test.preview-replay-witness"); }
        } removeWitness;
        const auto entityFile = editor.CreateContentCatalogueItem("character", config.projectContentRoot);
        ASSERT_TRUE(entityFile);
        ASSERT_TRUE(editor.OpenEntityEditor(*entityFile));
        for (int attempt = 0; attempt < 5000 && editor.IsEntityEditorLoading(); ++attempt) {
            editor.Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        editor.Tick();
        ASSERT_FALSE(editor.IsEntityEditorLoading());
        const auto entityRoot = editor.GetEntityEditorRoot();
        ASSERT_NE(entityRoot, Scene::kInvalidEntity);
        {
            const Editor::Editor::EntityDocumentScope scope(editor);
            auto& local = editor.GetActiveServices().GetEntityManager();
            editor.SelectEntity(entityRoot);
            const auto previewRig = editor.CreateDocumentSceneObject(Scene::Objects::SceneObjectKind::Skeleton3D);
            auto& localRig = local.GetComponent<Scene::Skeleton3DComponent>(previewRig);
            localRig.bones = skeleton.bones;
            editor.SelectEntity(previewRig);
            const auto previewGraph = editor.CreateDocumentSceneObject(Scene::Objects::SceneObjectKind::AnimationGraph);
            auto& tree = local.GetComponent<Scene::AnimationGraphComponent>(previewGraph);
            ASSERT_TRUE(Scene::InitializeAnimationExternalNode(tree.nodes[1], "test.preview-replay-witness"));
            local.GetComponent<Scene::AnimationDriverComponent>(previewGraph).target = previewRig;
        }
        ASSERT_TRUE(editor.PlayEntitySimulation());
        for (int i = 0; i < 4; ++i) editor.TickEntitySimulation(1.0/60.0);
        EXPECT_GT(proof.steps, 0U);
        EXPECT_FALSE(proof.sawLiveOwner);
        ASSERT_TRUE(editor.StopEntitySimulation());
        ASSERT_TRUE(editor.CloseEntityEditor(false));
        show(0, 13, 3);

        ASSERT_TRUE(editor.EnterPlayMode());
        EXPECT_NE(editor.GetPlaySessionGeneration(), generationA);
        frame(200); // ordinary unrecorded gameplay
        show(0, 13, 3);
        EXPECT_NE(begin(Scene::kInvalidEntity), AE_OK); // failed replacement preserves A
        show(0, 13, 3);

        callbacks.clear();
        ASSERT_EQ(begin(findOwner()), AE_OK);
        frame(201); frame(202);
        ASSERT_EQ(callbacks.size(), 2U);
        // A remains frozen while the new take records, including its first and last frames.
        show(1, 10, 3);
        show(0, 13, 3);
        ASSERT_TRUE(editor.StopPlayMode());
        ASSERT_TRUE(editor.EnterPlayMode()); // Restart can happen in one UI callback
        frame(300);
        EXPECT_EQ(callbacks.size(), 2U);
        show(0, 202, 2);
        show(1, 201, 2);

        ASSERT_EQ(begin(findOwner()), AE_OK);
        ASSERT_TRUE(editor.StopPlayMode()); // empty capture never replaces a good recording
        show(0, 202, 2);

        ASSERT_TRUE(editor.EnterPlayMode());
        ASSERT_EQ(begin(findOwner()), AE_OK);
        frame(400);
        ASSERT_EQ(api->stopReplay(host, view), AE_OK); // explicit stop is also a completed take
        frame(401);
        show(0, 400, 1);
        ASSERT_TRUE(editor.StopPlayMode());
        owner.RunUnload();
        PrunePluginViews(editor);
    }
    engine.Shutdown();
    std::filesystem::remove_all(scratch);
}

} // namespace
} // namespace AE::PluginServices::Tests
