// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "ae_ragdoll.h"
#include "animation_graph_component.h"
#include "entity_manager.h"
#include "event_system.h"
#include "hierarchy_component.h"
#include "memory_manager.h"
#include "plugin_service_registry.h"
#include "plugin_services_runtime.h"
#include "ragdoll_3d.h"
#include "scene_graph.h"
#include "skeleton_3d.h"
#include "transform_component.h"
#include "world_transform_component.h"

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

namespace AE::PluginRuntime::Tests {
namespace {

std::uint64_t Pack(const Scene::Entity entity) {
    return (static_cast<std::uint64_t>(entity.generation) << 32U) | entity.index;
}

Scene::Skeleton3DComponent MakeHumanoidSkeleton() {
    Scene::Skeleton3DComponent skeleton;
    skeleton.skeletonAssetPath = "Hero.fbx";
    const auto bone = [](const char* name, const int parent, const Math::Vector3 position) {
        Scene::SkeletonBone b;
        b.name = name;
        b.parentIndex = parent;
        b.localPosition = position;
        return b;
    };
    skeleton.bones = {bone("pelvis", -1, {0.0F, 1.0F, 0.0F}), bone("spine_01", 0, {0.0F, 0.2F, 0.0F}), bone("head", 1, {0.0F, 0.35F, 0.0F}),
                      bone("thigh_l", 0, {0.1F, -0.05F, 0.0F}), bone("shin_l", 3, {0.0F, -0.42F, 0.0F}), bone("foot_l", 4, {0.0F, -0.4F, 0.0F})};
    return skeleton;
}

class PluginRagdollServiceTest : public ::testing::Test {
protected:
    PluginRagdollServiceTest() : entities(memoryManager.GetDefaultAllocator(), eventSystem) {
        EXPECT_TRUE(RegisterRuntimePluginServices(services));
        BindCharacters(&entities, &sceneGraph);
        const Plugins::PluginServiceEntry entry = services.Find(AE_SERVICE_RAGDOLL);
        EXPECT_EQ(entry.requiredCapability, AE_CAPABILITY_RAGDOLL_CONTROL);
        table = static_cast<const AeRagdollService*>(entry.table);
    }
    ~PluginRagdollServiceTest() override {
        UnbindCharacters(&entities);
        UnregisterRuntimePluginServices(services);
    }
    Scene::Entity MakeCharacter() {
        const Scene::Entity entity = entities.CreateEntity();
        entities.AddComponent<Scene::TransformComponent>(entity, Scene::TransformComponent{});
        entities.AddComponent<Scene::WorldTransformComponent>(entity, Scene::WorldTransformComponent{});
        entities.AddComponent<Scene::AnimationGraphComponent>(entity, Scene::AnimationGraphComponent{});
        return entity;
    }
    /// A ragdoll under the character, over a skeleton of its own, as a character's is built.
    Scene::Entity GiveRagdoll(const Scene::Entity character) {
        const Scene::Entity skeleton = entities.CreateEntity();
        entities.AddComponent<Scene::TransformComponent>(skeleton, Scene::TransformComponent{});
        Scene::WorldTransformComponent world;
        world.dirty = false;
        entities.AddComponent<Scene::WorldTransformComponent>(skeleton, world);
        entities.AddComponent<Scene::Skeleton3DComponent>(skeleton, MakeHumanoidSkeleton());
        const Scene::Entity ragdoll = entities.CreateEntity();
        Scene::Ragdoll3DComponent component;
        component.skeleton = skeleton;
        entities.AddComponent<Scene::Ragdoll3DComponent>(ragdoll, component);
        Scene::HierarchyComponent parent;
        parent.parent = character;
        entities.AddComponent<Scene::HierarchyComponent>(ragdoll, parent);
        return ragdoll;
    }
    static AeRagdollRequest Request(const float x = 0.0F, const float y = 0.0F, const float z = 0.0F, const bool powered = false) {
        return AeRagdollRequest{sizeof(AeRagdollRequest), powered ? 1 : 0, {x, y, z}};
    }

    Memory::MemoryManager memoryManager;
    Events::EventSystem eventSystem;
    Scene::EntityManager entities;
    Scene::SceneGraph sceneGraph;
    Plugins::PluginServiceRegistry services;
    const AeRagdollService* table = nullptr;
};

TEST_F(PluginRagdollServiceTest, ACharacterHasARagdollWhenOneSitsOnItOrBelowIt) {
    const Scene::Entity character = MakeCharacter();
    EXPECT_EQ(table->hasRagdoll(nullptr, Pack(character)), 0U);
    const AeRagdollRequest request = Request();
    EXPECT_EQ(table->activate(nullptr, Pack(character), &request), AE_ERR_NOT_FOUND);
    GiveRagdoll(character);
    EXPECT_EQ(table->hasRagdoll(nullptr, Pack(character)), 1U);
    const Scene::Entity other = MakeCharacter();
    EXPECT_EQ(table->hasRagdoll(nullptr, Pack(other)), 0U) << "another character's ragdoll is not this one's";
    EXPECT_EQ(table->hasRagdoll(nullptr, 0xFFFFFFFFFFFFFFFFULL), 0U);
}

TEST_F(PluginRagdollServiceTest, ActivateRefusesWhatIsMalformed) {
    const Scene::Entity character = MakeCharacter();
    GiveRagdoll(character);
    EXPECT_EQ(table->activate(nullptr, Pack(character), nullptr), AE_ERR_INVALID_ARGUMENT);
    AeRagdollRequest bad = Request(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(table->activate(nullptr, Pack(character), &bad), AE_ERR_INVALID_ARGUMENT);
    bad = Request(0.0F, 200.0F, 0.0F);
    EXPECT_EQ(table->activate(nullptr, Pack(character), &bad), AE_ERR_INVALID_ARGUMENT);
    bad = Request();
    bad.structSize = 4U;
    EXPECT_EQ(table->activate(nullptr, Pack(character), &bad), AE_ERR_INVALID_ARGUMENT);
    AeRagdollState state{sizeof(AeRagdollState), 7, 7};
    EXPECT_EQ(table->state(nullptr, Pack(character), &state), AE_OK);
    EXPECT_EQ(state.active, 0) << "nothing was started";
    EXPECT_EQ(table->state(nullptr, Pack(character), nullptr), AE_ERR_INVALID_ARGUMENT);
}

TEST_F(PluginRagdollServiceTest, TheBodyFallsStandsUpAndIsGivenBack) {
    const Scene::Entity character = MakeCharacter();
    const Scene::Entity ragdoll = GiveRagdoll(character);
    const AeRagdollRequest request = Request(0.0F, 0.0F, 2.0F);
    ASSERT_EQ(table->activate(nullptr, Pack(character), &request), AE_OK);
    EXPECT_EQ(entities.GetComponent<Scene::Ragdoll3DComponent>(ragdoll).mode, Scene::RagdollMode::Simulating);
    AeRagdollState state{sizeof(AeRagdollState), 0, 0};
    ASSERT_EQ(table->state(nullptr, Pack(character), &state), AE_OK);
    EXPECT_EQ(state.active, 1);
    EXPECT_EQ(state.atRest, 0);
    EXPECT_EQ(table->release(nullptr, Pack(character)), AE_OK);
    EXPECT_EQ(entities.GetComponent<Scene::Ragdoll3DComponent>(ragdoll).mode, Scene::RagdollMode::Kinematic);
    EXPECT_EQ(table->release(nullptr, Pack(character)), AE_ERR_FAILED) << "it was not simulating any more";
    EXPECT_EQ(table->recover(nullptr, Pack(character)), AE_ERR_FAILED) << "nothing to stand up from";
    const AeRagdollRequest powered = Request(0.0F, 0.0F, 0.0F, true);
    ASSERT_EQ(table->activate(nullptr, Pack(character), &powered), AE_OK);
    EXPECT_EQ(entities.GetComponent<Scene::Ragdoll3DComponent>(ragdoll).mode, Scene::RagdollMode::Active);
    EXPECT_EQ(table->recover(nullptr, Pack(character)), AE_OK);
}

TEST_F(PluginRagdollServiceTest, ABodyThatCannotBeSimulatedIsRefusedNotPretended) {
    const Scene::Entity character = MakeCharacter();
    const Scene::Entity ragdoll = GiveRagdoll(character);
    entities.GetComponent<Scene::Ragdoll3DComponent>(ragdoll).skeleton = Scene::kInvalidEntity;
    const AeRagdollRequest request = Request();
    EXPECT_EQ(table->activate(nullptr, Pack(character), &request), AE_ERR_FAILED);
}

TEST_F(PluginRagdollServiceTest, AnUnboundWorldFindsNothing) {
    const Scene::Entity character = MakeCharacter();
    GiveRagdoll(character);
    UnbindCharacters(&entities);
    const AeRagdollRequest request = Request();
    EXPECT_EQ(table->hasRagdoll(nullptr, Pack(character)), 0U);
    EXPECT_EQ(table->activate(nullptr, Pack(character), &request), AE_ERR_NOT_FOUND);
    BindCharacters(&entities, &sceneGraph);
}

} // namespace
} // namespace AE::PluginRuntime::Tests
