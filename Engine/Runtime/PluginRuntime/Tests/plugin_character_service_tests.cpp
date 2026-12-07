// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "ae_character.h"
#include "ae_update.h"
#include "animation_graph_component.h"
#include "entity_manager.h"
#include "event_system.h"
#include "hierarchy_component.h"
#include "memory_manager.h"
#include "native_plugin_host.h"
#include "plugin_services_runtime.h"
#include "scene_graph.h"
#include "transform_component.h"
#include "world_transform_component.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PluginRuntime::Tests {
namespace {

constexpr float kPi = 3.14159265358979F;

const std::filesystem::path kCharacterPluginPath{AE_TEST_PLUGIN_CHARACTER_PATH};

struct ReportService final {
    AeServiceHeader header{sizeof(ReportService), 1U};
    void (*note)(const char* what) = nullptr;
    const char* (*argument)() = nullptr;
};

std::vector<std::string>& Notes() {
    static std::vector<std::string> notes;
    return notes;
}

std::string& Argument() {
    static std::string argument;
    return argument;
}

ReportService& Report() {
    static ReportService report{{sizeof(ReportService), 1U}, [](const char* what) { Notes().emplace_back(what); },
                                []() -> const char* { return Argument().c_str(); }};
    return report;
}

std::uint64_t Pack(const Scene::Entity entity) {
    return (static_cast<std::uint64_t>(entity.generation) << 32U) | entity.index;
}

// The service as a plugin finds it: by name from the registry, over a world with a scene graph.
class PluginCharacterServiceTest : public ::testing::Test {
protected:
    PluginCharacterServiceTest() : entities(memoryManager.GetDefaultAllocator(), eventSystem) {
        EXPECT_TRUE(RegisterRuntimePluginServices(services));
        BindCharacters(&entities, &sceneGraph);
        const Plugins::PluginServiceEntry entry = services.Find(AE_SERVICE_CHARACTER);
        EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_CHARACTER_CONTROL);
        table = static_cast<const AeCharacterService*>(entry.table);
    }
    ~PluginCharacterServiceTest() override {
        UnbindCharacters(&entities);
        UnregisterRuntimePluginServices(services);
    }
    Scene::Entity MakeCharacter() {
        const Scene::Entity entity = entities.CreateEntity();
        sceneGraph.AttachTransform(entities, entity, Scene::TransformComponent{});
        entities.AddComponent<Scene::AnimationGraphComponent>(entity, Scene::AnimationGraphComponent{});
        sceneGraph.Update(entities);
        return entity;
    }
    static AeCharacterClipRequest Request(const std::uint64_t clip) {
        AeCharacterClipRequest request{};
        request.structSize = sizeof(request);
        request.clip = clip;
        request.speed = 1.0F;
        request.fadeSeconds = 0.2F;
        return request;
    }
    const Scene::AnimationHostClip& Host(const Scene::Entity entity) {
        return entities.GetComponent<Scene::AnimationGraphComponent>(entity).hostClip;
    }

    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    Scene::EntityManager entities;
    Scene::SceneGraph sceneGraph;
    Plugins::PluginServiceRegistry services;
    const AeCharacterService* table = nullptr;
};

TEST_F(PluginCharacterServiceTest, OnlyAnEntityWithATransformAndAGraphIsACharacter) {
    const Scene::Entity character = MakeCharacter();
    EXPECT_EQ(table->isCharacter(nullptr, Pack(character)), 1U);
    const Scene::Entity plain = entities.CreateEntity();
    EXPECT_EQ(table->isCharacter(nullptr, Pack(plain)), 0U);
    EXPECT_EQ(table->isCharacter(nullptr, 0xFFFFFFFFFFFFFFFFULL), 0U);
    entities.DestroyEntity(character);
    EXPECT_EQ(table->isCharacter(nullptr, Pack(character)), 0U) << "a destroyed character is not one, whatever its slot holds now";
}

TEST_F(PluginCharacterServiceTest, APoseIsPlacedAndReadBackWithTheFacingFromPlusZTowardPlusX) {
    const Scene::Entity character = MakeCharacter();
    for (const float yaw : {0.0F, 0.5F, kPi / 2.0F, -2.0F, kPi - 0.01F}) {
        AeCharacterPose set{sizeof(AeCharacterPose), {3.0F, 0.5F, -2.0F}, yaw};
        ASSERT_EQ(table->setPose(nullptr, Pack(character), &set), AE_OK);
        sceneGraph.Update(entities);
        AeCharacterPose got{};
        ASSERT_EQ(table->pose(nullptr, Pack(character), &got), AE_OK);
        EXPECT_NEAR(got.position[0], 3.0F, 1e-4F);
        EXPECT_NEAR(got.position[1], 0.5F, 1e-4F);
        EXPECT_NEAR(got.position[2], -2.0F, 1e-4F);
        EXPECT_NEAR(std::remainder(got.yaw - yaw, 2.0F * kPi), 0.0F, 1e-3F) << "yaw " << yaw;
    }
    // The character really faces that way: its forward (-Z of its rotation) is (sin yaw, 0, cos yaw).
    AeCharacterPose east{sizeof(AeCharacterPose), {0.0F, 0.0F, 0.0F}, kPi / 2.0F};
    ASSERT_EQ(table->setPose(nullptr, Pack(character), &east), AE_OK);
    sceneGraph.Update(entities);
    const Math::Vector3 forward = Math::RotateVector(entities.GetComponent<Scene::WorldTransformComponent>(character).worldRotation, Math::Vector3{0.0F, 0.0F, -1.0F});
    EXPECT_NEAR(forward.x, 1.0F, 1e-4F);
    EXPECT_NEAR(forward.z, 0.0F, 1e-4F);
}

TEST_F(PluginCharacterServiceTest, APoseThatCannotBeUsedIsRefusedAndNothingMoves) {
    const Scene::Entity character = MakeCharacter();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    AeCharacterPose bad{sizeof(AeCharacterPose), {nan, 0.0F, 0.0F}, 0.0F};
    EXPECT_EQ(table->setPose(nullptr, Pack(character), &bad), AE_ERR_INVALID_ARGUMENT);
    bad = AeCharacterPose{sizeof(AeCharacterPose), {0.0F, 0.0F, 0.0F}, nan};
    EXPECT_EQ(table->setPose(nullptr, Pack(character), &bad), AE_ERR_INVALID_ARGUMENT);
    bad = AeCharacterPose{sizeof(AeCharacterPose), {2.0e6F, 0.0F, 0.0F}, 0.0F};
    EXPECT_EQ(table->setPose(nullptr, Pack(character), &bad), AE_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(table->setPose(nullptr, Pack(character), nullptr), AE_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(table->pose(nullptr, Pack(character), nullptr), AE_ERR_INVALID_ARGUMENT);
    AeCharacterPose good{sizeof(AeCharacterPose), {1.0F, 0.0F, 0.0F}, 0.0F};
    EXPECT_EQ(table->setPose(nullptr, 0xFFFFFFFFFFFFFFFFULL, &good), AE_ERR_NOT_FOUND);
    EXPECT_NEAR(entities.GetComponent<Scene::TransformComponent>(character).localPosition.x, 0.0F, 1e-6F);
}

TEST_F(PluginCharacterServiceTest, ACharacterWithAParentIsNotPlacedByItself) {
    const Scene::Entity parent = MakeCharacter();
    const Scene::Entity child = MakeCharacter();
    sceneGraph.SetParent(entities, child, parent);
    AeCharacterPose pose{sizeof(AeCharacterPose), {1.0F, 0.0F, 0.0F}, 0.0F};
    EXPECT_EQ(table->setPose(nullptr, Pack(child), &pose), AE_ERR_UNSUPPORTED);
    EXPECT_EQ(table->setPose(nullptr, Pack(parent), &pose), AE_OK);
}

TEST_F(PluginCharacterServiceTest, APlayRequestIsWrittenForTheGraphToTakeAndCanBeSeenInTheState) {
    const Scene::Entity character = MakeCharacter();
    AeCharacterClipRequest request = Request(77U);
    request.timeSeconds = 0.4;
    request.speed = 1.5F;
    request.loop = 1;
    ASSERT_EQ(table->playClip(nullptr, Pack(character), &request), AE_OK);
    EXPECT_TRUE(Host(character).playRequested);
    EXPECT_EQ(Host(character).clip.value, 77U);
    EXPECT_DOUBLE_EQ(Host(character).timeSeconds, 0.4);
    EXPECT_FLOAT_EQ(Host(character).speed, 1.5F);
    EXPECT_TRUE(Host(character).loop);
    AeCharacterClipState state{};
    ASSERT_EQ(table->clipState(nullptr, Pack(character), &state), AE_OK);
    EXPECT_EQ(state.active, 1) << "a request that waits counts";
    EXPECT_EQ(state.clip, 77U);
    EXPECT_DOUBLE_EQ(state.timeSeconds, 0.4);
    EXPECT_FLOAT_EQ(state.weight, 0.0F);
}

TEST_F(PluginCharacterServiceTest, ARequestOutOfRangeIsRefusedWholeAndTheCharacterKeepsWhatItPlays) {
    const Scene::Entity character = MakeCharacter();
    ASSERT_EQ(table->playClip(nullptr, Pack(character), &(const AeCharacterClipRequest&)Request(5U)), AE_OK);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto refuses = [&](const auto& change) {
        AeCharacterClipRequest request = Request(9U);
        change(request);
        return table->playClip(nullptr, Pack(character), &request) == AE_ERR_INVALID_ARGUMENT;
    };
    EXPECT_TRUE(refuses([](AeCharacterClipRequest& r) { r.clip = 0U; }));
    EXPECT_TRUE(refuses([](AeCharacterClipRequest& r) { r.timeSeconds = -1.0; }));
    EXPECT_TRUE(refuses([](AeCharacterClipRequest& r) { r.timeSeconds = std::nan(""); }));
    EXPECT_TRUE(refuses([&](AeCharacterClipRequest& r) { r.speed = nan; }));
    EXPECT_TRUE(refuses([](AeCharacterClipRequest& r) { r.speed = 100.0F; }));
    EXPECT_TRUE(refuses([](AeCharacterClipRequest& r) { r.fadeSeconds = -0.1F; }));
    EXPECT_TRUE(refuses([](AeCharacterClipRequest& r) { r.fadeSeconds = 61.0F; }));
    EXPECT_EQ(table->playClip(nullptr, Pack(character), nullptr), AE_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(Host(character).clip.value, 5U);
    EXPECT_EQ(table->playClip(nullptr, 0xFFFFFFFFFFFFFFFFULL, &(const AeCharacterClipRequest&)Request(5U)), AE_ERR_NOT_FOUND);
}

TEST_F(PluginCharacterServiceTest, ReleasingAsksTheGraphToFadeAndCancelsAWaitingRequest) {
    const Scene::Entity character = MakeCharacter();
    EXPECT_EQ(table->releaseClip(nullptr, Pack(character), 0.3F), AE_OK) << "nothing plays: nothing to do";
    EXPECT_FALSE(Host(character).releaseRequested);
    ASSERT_EQ(table->playClip(nullptr, Pack(character), &(const AeCharacterClipRequest&)Request(5U)), AE_OK);
    EXPECT_EQ(table->releaseClip(nullptr, Pack(character), 0.3F), AE_OK);
    EXPECT_FALSE(Host(character).playRequested) << "asked and let go before it was taken: it never plays";
    EXPECT_FALSE(Host(character).active);
    // A clip the graph has taken is faded out.
    entities.GetComponent<Scene::AnimationGraphComponent>(character).hostClip.active = true;
    entities.GetComponent<Scene::AnimationGraphComponent>(character).hostClip.playing = Asset::AssetGuid{5U};
    EXPECT_EQ(table->releaseClip(nullptr, Pack(character), 0.3F), AE_OK);
    EXPECT_TRUE(Host(character).releaseRequested);
    EXPECT_FLOAT_EQ(Host(character).releaseSeconds, 0.3F);
    EXPECT_EQ(table->releaseClip(nullptr, Pack(character), -1.0F), AE_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(table->releaseClip(nullptr, 0xFFFFFFFFFFFFFFFFULL, 0.3F), AE_ERR_NOT_FOUND);
}

TEST_F(PluginCharacterServiceTest, APluginRunsOverTimeThroughTheUpdateServiceAndActsOnACharacter) {
    Notes().clear();
    const Scene::Entity character = MakeCharacter();
    Argument() = std::to_string(Pack(character));
    ASSERT_TRUE(services.Register("ae.report.v1", &Report()));
    Plugins::NativePluginRegistry registry;
    Plugins::NativePluginHost host(registry, &services);
    const Plugins::NativePluginLoadResult loaded = host.Load(kCharacterPluginPath);
    ASSERT_TRUE(loaded.IsLoaded()) << loaded.message;
    const auto noted = [](const std::string& line) { return std::ranges::find(Notes(), line) != Notes().end(); };
    EXPECT_TRUE(noted("is a character"));
    EXPECT_TRUE(noted("no callback refused"));
    EXPECT_TRUE(noted("no handle refused"));
    EXPECT_TRUE(noted("registered"));
    EXPECT_TRUE(noted("second registered"));
    EXPECT_TRUE(noted("unknown handle refused"));
    EXPECT_TRUE(noted("accepted 32")) << "32 callbacks per plugin, and the 33rd is refused";
    const std::vector<std::string> initialNotes = Notes();
    // The frames: callbacks run in order, with the frame's time.
    Notes().clear();
    RunPluginUpdates(0.016F);
    EXPECT_TRUE(noted("tick 1 dt=0.016"));
    EXPECT_TRUE(noted("pose set"));
    EXPECT_TRUE(noted("clip asked"));
    EXPECT_NEAR(entities.GetComponent<Scene::TransformComponent>(character).localPosition.x, 4.0F, 1e-4F);
    EXPECT_TRUE(Host(character).playRequested);
    EXPECT_EQ(Host(character).clip.value, 77U);
    EXPECT_DOUBLE_EQ(Host(character).timeSeconds, 0.5);
    // A callback that removes another stops it for the rest of that frame.
    Notes().clear();
    RunPluginUpdates(0.02F);
    EXPECT_TRUE(noted("tick 2 dt=0.020"));
    EXPECT_TRUE(noted("second removed"));
    EXPECT_EQ(std::ranges::count(Notes(), "second ran"), 0) << "removed by the callback before it, it does not run later in that frame";
    RunPluginUpdates(0.02F);
    EXPECT_EQ(std::ranges::count(Notes(), "second ran"), 0) << "an unregistered callback does not run again";
    // Time that is not usable runs nothing.
    const std::size_t before = Notes().size();
    RunPluginUpdates(std::numeric_limits<float>::quiet_NaN());
    RunPluginUpdates(-1.0F);
    EXPECT_EQ(Notes().size(), before);
    // Commands: the plugin's names are the game's way in.
    EXPECT_NE(std::ranges::find(initialNotes, "echo registered"), initialNotes.end());
    EXPECT_NE(std::ranges::find(initialNotes, "duplicate refused"), initialNotes.end());
    EXPECT_NE(std::ranges::find(initialNotes, "another plugin's name refused"), initialNotes.end());
    EXPECT_NE(std::ranges::find(initialNotes, "empty command refused"), initialNotes.end());
    EXPECT_NE(std::ranges::find(initialNotes, "bad characters refused"), initialNotes.end());
    EXPECT_NE(std::ranges::find(initialNotes, "no handler refused"), initialNotes.end());
    EXPECT_NE(std::ranges::find(initialNotes, "unknown command refused"), initialNotes.end());
    const CommandResult echoed = InvokePluginCommand("ae.test-character.echo", R"({"a":1})");
    ASSERT_TRUE(echoed.ok) << echoed.error;
    EXPECT_EQ(echoed.answer, R"({"ok":true,"echo":{"a":1}})");
    const CommandResult big = InvokePluginCommand("ae.test-character.echo", R"({"big":true})");
    ASSERT_TRUE(big.ok) << big.error;
    EXPECT_GT(big.answer.size(), 3000U) << "an answer larger than the first buffer is fetched whole";
    EXPECT_EQ(big.answer.back(), '}');
    const CommandResult broken = InvokePluginCommand("ae.test-character.broken", "{}");
    EXPECT_FALSE(broken.ok);
    EXPECT_NE(broken.error.find("failed"), std::string::npos);
    EXPECT_FALSE(InvokePluginCommand("ae.test-character.ghost", "{}").ok);
    EXPECT_FALSE(InvokePluginCommand("ae.test-character.echo", std::string((1U << 20U) + 1U, ' ')).ok) << "arguments are bounded";
    const std::vector<std::string> names = PluginCommandNames();
    EXPECT_NE(std::ranges::find(names, "ae.test-character.echo"), names.end());
    // The plugin unloads: its callbacks and commands go before its library does.
    EXPECT_TRUE(host.Unload("ae.test-character"));
    const std::size_t afterUnload = Notes().size();
    RunPluginUpdates(0.016F);
    EXPECT_EQ(Notes().size(), afterUnload) << "nothing of an unloaded plugin runs";
    EXPECT_FALSE(InvokePluginCommand("ae.test-character.echo", "{}").ok) << "its commands went with it";
    EXPECT_TRUE(PluginCommandNames().empty());
}

TEST(PluginCharacterServiceUnbound, ACallWithoutAPluginBehindItIsDenied) {
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterRuntimePluginServices(services));
    const auto* table = static_cast<const AeUpdateService*>(services.Find(AE_SERVICE_UPDATE).table);
    ASSERT_NE(table, nullptr);
    EXPECT_EQ(services.Find(AE_SERVICE_UPDATE).requiredCapability, AE_CAPABILITY_RUNTIME_UPDATE);
    std::uint64_t handle = 0U;
    EXPECT_EQ(table->registerUpdate(nullptr, [](void*, float) {}, nullptr, &handle), AE_ERR_DENIED);
    EXPECT_EQ(table->unregisterUpdate(nullptr, 1U), AE_ERR_INVALID_ARGUMENT);
    UnregisterRuntimePluginServices(services);
}

TEST(PluginCharacterServiceUnbound, WithoutAWorldNothingIsACharacter) {
    BindCharacters(nullptr, nullptr);
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterRuntimePluginServices(services));
    const auto* table = static_cast<const AeCharacterService*>(services.Find(AE_SERVICE_CHARACTER).table);
    ASSERT_NE(table, nullptr);
    EXPECT_EQ(table->isCharacter(nullptr, 1U), 0U);
    AeCharacterPose pose{};
    EXPECT_EQ(table->pose(nullptr, 1U, &pose), AE_ERR_NOT_FOUND);
    EXPECT_EQ(table->releaseClip(nullptr, 1U, 0.1F), AE_ERR_NOT_FOUND);
    UnregisterRuntimePluginServices(services);
}

TEST(PluginCharacterServiceUnbound, AnotherWorldDoesNotUnbindThisOne) {
    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    Scene::EntityManager mine{memoryManager.GetDefaultAllocator(), eventSystem};
    Scene::EntityManager other{memoryManager.GetDefaultAllocator(), eventSystem};
    Scene::SceneGraph sceneGraph;
    BindCharacters(&mine, &sceneGraph);
    UnbindCharacters(&other);
    const Scene::Entity entity = mine.CreateEntity();
    sceneGraph.AttachTransform(mine, entity, Scene::TransformComponent{});
    mine.AddComponent<Scene::AnimationGraphComponent>(entity, Scene::AnimationGraphComponent{});
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterRuntimePluginServices(services));
    const auto* table = static_cast<const AeCharacterService*>(services.Find(AE_SERVICE_CHARACTER).table);
    EXPECT_EQ(table->isCharacter(nullptr, Pack(entity)), 1U);
    UnbindCharacters(&mine);
    EXPECT_EQ(table->isCharacter(nullptr, Pack(entity)), 0U);
    UnregisterRuntimePluginServices(services);
}

} // namespace
} // namespace AE::PluginRuntime::Tests
