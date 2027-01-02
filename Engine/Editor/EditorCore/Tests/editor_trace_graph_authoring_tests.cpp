// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include "editor.h"
#include "engine_core.h"
#include "plugin_host_context.h"
#include "animation_external_node.h"
#include "animation_driver_component.h"
#include "name_component.h"
#include "scene_object_type.h"
#include "ae_file_envelope.h"
#include "Support/test_scratch.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <gtest/gtest.h>

namespace AE::PluginRuntime { const AeGraphService* GraphServiceTable() noexcept; }
namespace AE::Editor::Tests {
namespace {
const char* kType = "test.trace_author";
AeGraphNodeType Descriptor() {
    AeGraphNodeType type{};
    type.structSize = sizeof(type);
    type.typeName = kType;
    type.validate = [](void*, const AeGraphNodeView*, char*, uint32_t) -> uint32_t { return 0; };
    type.describe = [](void*, const AeGraphNodeView*, char* out, uint32_t cap) -> uint32_t {
        constexpr char text[] =
            "number\tminimumSwitch\tSwitch\t\t0\t10\t0.01\t1\t\n"
            "number\tminimumImprovement\tImprovement\t\t0\t1\t0.01\t0.1\t\n"
            "number\tswing.weight1\tSwing 1\t\t0.1\t4\t0.05\t1\t\n"
            "number\tswing.weight2\tSwing 2\t\t0.1\t4\t0.05\t1\t\n"
            "number\tswing.weight3\tSwing 3\t\t0.1\t4\t0.05\t1\t\n"
            "number\tswing.weight4\tSwing 4\t\t0.1\t4\t0.05\t1\t\n"
            "number\tswing.weight5\tSwing 5\t\t0.1\t4\t0.05\t1\t\n"
            "number\tswing.continuity\tContinuity\t\t0.1\t4\t0.05\t1\t\n"
            "number\tswing.velocity\tVelocity\t\t0.1\t4\t0.05\t1\t\n"
            "number\tswing.responseScale\tResponse\t\t0.25\t4\t0.05\t1\t\n";
        if (out && cap) { const auto n = std::min<std::size_t>(cap - 1, sizeof(text)-1); std::memcpy(out,text,n); out[n]=0; }
        return sizeof(text);
    };
    type.create = [](void*, const AeGraphNodeView* node) -> void* {
        auto* value = new double(1);
        static_cast<void>(PluginRuntime::GraphServiceTable()->settingNumber(node,"minimumSwitch",value));
        return value;
    };
    type.clone = [](void*, void* value) -> void* { return new double(*static_cast<double*>(value)); };
    type.destroy = [](void*, void* value) { delete static_cast<double*>(value); };
    type.step = [](void*, void* value, const AeGraphStepContext*, const AeGraphStep*, AeGraphPlayback* out) -> int32_t {
        out->clip = *static_cast<double*>(value) < 0.5 ? 8 : 7; out->speed = 1; out->loop = 1; return 1;
    };
    return type;
}
Core::EngineConfig Config() {
    Core::EngineConfig c{};
    c.headless=true; c.logFilePath="trace-editor.log"; c.settingsFilePath="trace-editor-settings.json";
    c.assetDatabaseFilePath="trace-editor-assets.json"; c.saveDirectoryPath="trace-editor-saves";
    c.shaderCachePath="trace-editor-shader-cache";
    c.shaderSourceRealDirectory=::AE::Tests::RepositoryRoot()/"Engine/Runtime/RHI/Shader/built_in";
    c.shaderSourceMountPrefix="shaders";
    return c;
}
TEST(EditorTraceGraphAuthoring, SavedOwnerIdentityPreviewUndoRedoAndReopen) {
    const auto file = ::AE::Tests::ScratchPath("trace-source.aescene");
    Core::EngineCore engine(Config());
    engine.Init(); ASSERT_TRUE(engine.Load());
    const auto* service = PluginRuntime::GraphServiceTable();
    Plugins::PluginHostContext host("test.trace", {AE_CAPABILITY_RUNTIME_GRAPH}, nullptr, nullptr);
    Plugins::PluginHostContext other("test.other", {AE_CAPABILITY_RUNTIME_GRAPH}, nullptr, nullptr);
    const auto descriptor = Descriptor();
    ASSERT_EQ(service->registerNodeType(host.Host(),&descriptor),AE_OK);
    {
        Editor editor(engine.GetServices(),file,100,&engine);
        editor.Init();
        auto& entities = engine.GetServices().GetEntityManager();
        const auto make = [&](const char* name) {
            auto owner = editor.CreateDocumentSceneObject(Scene::Objects::SceneObjectKind::Object3D);
            editor.SelectEntity(owner);
            EXPECT_TRUE(editor.SetSelectedEntityName(name));
            Scene::AnimationGraphComponent graph;
            graph.nodes[1].id=2;
            EXPECT_TRUE(Scene::InitializeAnimationExternalNode(graph.nodes[1],kType));
            entities.AddComponent<Scene::AnimationGraphComponent>(owner, graph);
            entities.AddComponent<Scene::AnimationDriverComponent>(owner, Scene::AnimationDriverComponent{});
            return owner;
        };
        const auto a = make("First graph"), b = make("Second graph");
        ASSERT_NE(a,Scene::kInvalidEntity); ASSERT_NE(b,Scene::kInvalidEntity);
        ASSERT_TRUE(editor.SaveScene());
        const auto original=Asset::ReadAeFile(file); ASSERT_TRUE(original);
        ASSERT_TRUE(editor.EnterPlayMode());
        std::uint64_t token=0, unused=0;
        AeGraphAuthorRequest pin{sizeof(pin),AE_GRAPH_AUTHOR_CAPTURE,0,a.index,a.generation,2,kType,nullptr,0};
        EXPECT_EQ(service->author(other.Host(),&pin,&unused),AE_ERR_DENIED);
        auto wrong=pin; wrong.nodeId=99;
        EXPECT_EQ(service->author(host.Host(),&wrong,&unused),AE_ERR_NOT_FOUND);
        ASSERT_EQ(service->author(host.Host(),&pin,&token),AE_OK);
        ASSERT_NE(token,0U);
        AeGraphAuthorNumber values[]{{"minimumSwitch",1,0},{"minimumImprovement",.1F,0},
            {"swing.weight1",1,.25F},{"swing.weight2",1,.5F},{"swing.weight3",1,.75F},
            {"swing.weight4",1,2.F},{"swing.weight5",1,3.F},{"swing.continuity",1,.5F},
            {"swing.velocity",1,2.F},{"swing.responseScale",1,.5F}};
        static_assert(std::size(values)==AE_GRAPH_AUTHOR_MAX_NUMBERS);
        AeGraphAuthorRequest apply{sizeof(apply),AE_GRAPH_AUTHOR_APPLY,token,0,0,0,kType,values,AE_GRAPH_AUTHOR_MAX_NUMBERS};
        EXPECT_EQ(service->author(host.Host(),&apply,&unused),AE_ERR_BUSY);
        ASSERT_TRUE(editor.StopPlayMode());
        auto find=[&](const char* name) {
            Scene::Entity found=Scene::kInvalidEntity;
            entities.ForEach<Scene::NameComponent,Scene::AnimationGraphComponent>([&](auto owner,const auto& n,const auto&) {
                if(n.name==name) found=owner;
            });
            return found;
        };
        const auto clip=[&](const char* name) -> std::uint64_t {
            const auto e=find(name);
            if(!entities.IsAlive(e)) return 0;
            auto& graph=entities.GetComponent<Scene::AnimationGraphComponent>(e);
            const auto type=Scene::AnimationExternalNodes().Find(kType);
            auto instance=type->Create(graph.nodes[1]);
            const Scene::AnimationExternalContext context{graph.nodes[1],graph.parameters};
            const auto played=instance->Step(context);
            return played?played->clip.value:0;
        };
        auto otherOwner=find("Second graph");
        ASSERT_TRUE(entities.IsAlive(otherOwner));
        editor.SelectEntity(otherOwner); // The selection deliberately points elsewhere.
        ASSERT_TRUE(editor.SetSelectedEntityName("Dirty unrelated edit"));
        EXPECT_EQ(service->author(host.Host(),&apply,&unused),AE_ERR_BUSY);
        ASSERT_TRUE(editor.Undo());
        EXPECT_EQ(clip("First graph"),7U); EXPECT_EQ(clip("Second graph"),7U);
        EXPECT_EQ(Asset::ReadAeFile(file)->second,original->second);
        auto stale=apply; stale.token=token+1;
        EXPECT_EQ(service->author(host.Host(),&stale,&unused),AE_ERR_NOT_FOUND);
        values[9].value=.1F; // invalid last field cannot partially apply the first nine
        EXPECT_EQ(service->author(host.Host(),&apply,&unused),AE_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(Asset::ReadAeFile(file)->second,original->second);
        EXPECT_EQ(clip("First graph"),7U);
        values[9].value=.5F;
        const auto originalPermissions=std::filesystem::status(file).permissions();
        std::error_code ec;
        std::filesystem::permissions(file,std::filesystem::perms::owner_write|
            std::filesystem::perms::group_write|std::filesystem::perms::others_write,
            std::filesystem::perm_options::remove,ec);
        if (!ec && (std::filesystem::status(file).permissions() & std::filesystem::perms::owner_write)==std::filesystem::perms::none) {
            EXPECT_EQ(service->author(host.Host(),&apply,&unused),AE_ERR_FAILED);
            EXPECT_EQ(clip("First graph"),7U);
        }
        std::filesystem::permissions(file,originalPermissions,ec);
        ASSERT_FALSE(ec);
        ASSERT_EQ(service->author(host.Host(),&apply,&unused),AE_OK);
        ASSERT_FALSE(editor.IsSceneDirty());
        EXPECT_EQ(clip("First graph"),8U); EXPECT_EQ(clip("Second graph"),7U);
        const auto changed=Asset::ReadAeFile(file); ASSERT_TRUE(changed);
        EXPECT_NE(changed->second,original->second);
        ASSERT_TRUE(editor.EnterPlayMode());
        EXPECT_EQ(clip("First graph"),8U); EXPECT_EQ(clip("Second graph"),7U);
        ASSERT_TRUE(editor.StopPlayMode());
        auto undo=apply;undo.operation=AE_GRAPH_AUTHOR_UNDO;undo.count=0;undo.numbers=nullptr;
        ASSERT_EQ(service->author(host.Host(),&undo,&unused),AE_OK);
        EXPECT_EQ(clip("First graph"),7U);
        EXPECT_EQ(Asset::ReadAeFile(file)->second,original->second);
        undo.operation=AE_GRAPH_AUTHOR_REDO;
        ASSERT_EQ(service->author(host.Host(),&undo,&unused),AE_OK);
        EXPECT_EQ(Asset::ReadAeFile(file)->second,changed->second);
        ASSERT_TRUE(editor.LoadScene());
        EXPECT_EQ(clip("First graph"),8U); EXPECT_EQ(clip("Second graph"),7U);
        EXPECT_NE(service->author(host.Host(),&undo,&unused),AE_OK);
        editor.Shutdown();
    }
    host.RunUnload(); other.RunUnload();
    engine.Shutdown();
}
} // namespace
} // namespace AE::Editor::Tests
