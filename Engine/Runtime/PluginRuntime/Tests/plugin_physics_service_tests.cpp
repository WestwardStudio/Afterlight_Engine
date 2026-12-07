// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "ae_physics.h"
#include "collider_component.h"
#include "entity_manager.h"
#include "event_system.h"
#include "memory_manager.h"
#include "native_plugin_host.h"
#include "plugin_services_runtime.h"
#include "raycast_system.h"
#include "scene_graph.h"
#include "transform_component.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PluginRuntime::Tests {
namespace {

const std::filesystem::path kPhysicsPluginPath{AE_TEST_PLUGIN_PHYSICS_PATH};

struct ReportService final {
    AeServiceHeader header{sizeof(ReportService), 1U};
    void (*note)(const char* what) = nullptr;
    const char* (*argument)() = nullptr;
};

std::vector<std::string>& Notes() {
    static std::vector<std::string> notes;
    return notes;
}

ReportService& Report() {
    static ReportService report{{sizeof(ReportService), 1U}, [](const char* what) { Notes().emplace_back(what); }, nullptr};
    return report;
}

TEST(PluginPhysicsService, APluginAsksTheWorldARayAndShapeCastsAndGetsTheEnginesAnswers) {
    Notes().clear();
    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    Scene::EntityManager entities{memoryManager.GetDefaultAllocator(), eventSystem};
    Scene::SceneGraph sceneGraph;
    Physics::RaycastSystem raycast;

    const Scene::Entity box = entities.CreateEntity();
    Scene::TransformComponent local;
    local.localPosition = Math::Vector3{5.0F, 0.0F, 0.0F};
    sceneGraph.AttachTransform(entities, box, local);
    sceneGraph.Update(entities);
    Scene::ColliderComponent collider{Math::Vector3{1.0F, 1.0F, 1.0F}};
    collider.collisionLayer = 1U;
    entities.AddComponent<Scene::ColliderComponent>(box, collider);

    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(services.Register("ae.report.v1", &Report()));
    ASSERT_TRUE(RegisterRuntimePluginServices(services));
    BindPhysics(&entities, &raycast);

    Plugins::NativePluginRegistry registry;
    Plugins::NativePluginHost host(registry, &services);
    const Plugins::NativePluginLoadResult loaded = host.Load(kPhysicsPluginPath);
    ASSERT_TRUE(loaded.IsLoaded()) << loaded.message;

    const auto noted = [](const std::string& line) { return std::ranges::find(Notes(), line) != Notes().end(); };
    EXPECT_TRUE(noted("ray: hit d=4.00 p=4.00,0.00,0.00 n=-1.00,0.00,0.00 flags=0")) << "a direction of length 2 still gives metres";
    EXPECT_TRUE(noted("ray away: none"));
    EXPECT_TRUE(noted("ray too short: none"));
    EXPECT_TRUE(noted("ray wrong layer: none"));
    EXPECT_TRUE(noted("ray no direction: none"));
    EXPECT_TRUE(noted("ray not finite: none"));
    EXPECT_TRUE(noted("ray negative distance: none"));
    EXPECT_TRUE(noted("ray no output: none"));
    EXPECT_TRUE(noted("sphere negative radius: none"));
    // A sphere of 0.5 stops half a metre short of the face; the box is approximated by its widened bounds.
    const auto sphere = std::ranges::find_if(Notes(), [](const std::string& n) { return n.rfind("sphere: hit", 0U) == 0U; });
    ASSERT_NE(sphere, Notes().end());
    EXPECT_NE(sphere->find("d=3.50"), std::string::npos) << *sphere;
    EXPECT_NE(sphere->find("n=-1.00,0.00,0.00"), std::string::npos) << *sphere;
    const auto capsule = std::ranges::find_if(Notes(), [](const std::string& n) { return n.rfind("capsule: hit", 0U) == 0U; });
    ASSERT_NE(capsule, Notes().end());
    EXPECT_NE(capsule->find("flags=1"), std::string::npos) << "a capsule cast is conservative, and says so: " << *capsule;
    const auto inside = std::ranges::find_if(Notes(), [](const std::string& n) { return n.rfind("ray from inside", 0U) == 0U; });
    ASSERT_NE(inside, Notes().end());
    EXPECT_NE(inside->find("n=0.00,0.00,0.00"), std::string::npos) << *inside;
    EXPECT_NE(inside->find("flags=2"), std::string::npos) << "started inside is flagged: " << *inside;

    EXPECT_TRUE(host.Unload("ae.test-physics"));
    UnbindPhysics(&entities);
    UnregisterRuntimePluginServices(services);
}

TEST(PluginPhysicsService, WithoutAWorldTheQueriesFindNothing) {
    BindPhysics(nullptr, nullptr);
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterRuntimePluginServices(services));
    const Plugins::PluginServiceEntry entry = services.Find(AE_SERVICE_PHYSICS);
    ASSERT_NE(entry.table, nullptr);
    EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_PHYSICS_QUERY);
    const auto* table = static_cast<const AePhysicsService*>(entry.table);
    const float origin[3] = {0.0F, 0.0F, 0.0F};
    const float direction[3] = {1.0F, 0.0F, 0.0F};
    AePhysicsHit hit{};
    EXPECT_EQ(table->raycast(nullptr, origin, direction, 10.0F, 0xFFFFFFFFU, &hit), 0U);
    EXPECT_EQ(table->sphereCast(nullptr, origin, direction, 0.5F, 10.0F, 0xFFFFFFFFU, &hit), 0U);
    EXPECT_EQ(table->capsuleCast(nullptr, origin, direction, 0.5F, 1.8F, 10.0F, 0xFFFFFFFFU, &hit), 0U);
    UnregisterRuntimePluginServices(services);
}

TEST(PluginPhysicsService, AnotherWorldDoesNotUnbindThisOne) {
    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    Scene::EntityManager mine{memoryManager.GetDefaultAllocator(), eventSystem};
    Scene::EntityManager other{memoryManager.GetDefaultAllocator(), eventSystem};
    Physics::RaycastSystem raycast;
    BindPhysics(&mine, &raycast);
    UnbindPhysics(&other);
    Plugins::PluginServiceRegistry services;
    ASSERT_TRUE(RegisterRuntimePluginServices(services));
    const auto* table = static_cast<const AePhysicsService*>(services.Find(AE_SERVICE_PHYSICS).table);
    const float origin[3] = {0.0F, 0.0F, 0.0F};
    const float direction[3] = {1.0F, 0.0F, 0.0F};
    AePhysicsHit hit{};
    EXPECT_EQ(table->raycast(nullptr, origin, direction, 10.0F, 0xFFFFFFFFU, &hit), 0U) << "still bound: asks an empty world";
    UnbindPhysics(&mine);
    UnregisterRuntimePluginServices(services);
}

} // namespace
} // namespace AE::PluginRuntime::Tests
