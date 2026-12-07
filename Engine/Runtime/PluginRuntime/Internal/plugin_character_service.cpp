// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_runtime_internal.h"

#include "animation_graph_component.h"
#include "hierarchy_component.h"
#include "i_entity_manager.h"
#include "i_scene_graph.h"
#include "plugin_services_runtime.h"
#include "transform_component.h"
#include "world_transform_component.h"

#include <cmath>
#include <mutex>
#include <numbers>

namespace AE::PluginRuntime {

namespace {

constexpr float kMaximumDistance = 1.0e6F;
constexpr float kMaximumSpeed = 16.0F;
constexpr float kMaximumFadeSeconds = 60.0F;

struct Bound final {
    Scene::IEntityManager* entities = nullptr;
    Scene::ISceneGraph* sceneGraph = nullptr;
};

std::mutex g_mutex;
Bound g_bound;

Bound Current() {
    std::scoped_lock lock(g_mutex);
    return g_bound;
}

[[nodiscard]] Scene::Entity Unpack(const std::uint64_t entity) noexcept {
    return Scene::Entity{static_cast<std::uint32_t>(entity & 0xFFFFFFFFU), static_cast<std::uint32_t>(entity >> 32U)};
}

/// The character an entity names: alive, with a transform and an animation graph.
[[nodiscard]] bool IsCharacterIn(const Bound& bound, const Scene::Entity entity) {
    return bound.entities != nullptr && bound.entities->IsAlive(entity) &&
           bound.entities->HasComponent<Scene::TransformComponent>(entity) &&
           bound.entities->HasComponent<Scene::AnimationGraphComponent>(entity);
}

[[nodiscard]] bool Finite(const float value) noexcept {
    return std::isfinite(value);
}

std::uint32_t IsCharacter(const AeHost*, const std::uint64_t entity) {
    return IsCharacterIn(Current(), Unpack(entity)) ? 1U : 0U;
}

AeResult Pose(const AeHost*, const std::uint64_t entity, AeCharacterPose* out) {
    const Bound bound = Current();
    const Scene::Entity character = Unpack(entity);
    if (out == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (!IsCharacterIn(bound, character) || !bound.entities->HasComponent<Scene::WorldTransformComponent>(character)) {
        return AE_ERR_NOT_FOUND;
    }
    const Scene::WorldTransformComponent& world = bound.entities->GetComponent<Scene::WorldTransformComponent>(character);
    // A character faces its forward, which the engine takes as -Z of its rotation.
    const Math::Vector3 forward = Math::RotateVector(world.worldRotation, Math::Vector3{0.0F, 0.0F, -1.0F});
    out->position[0] = world.worldPosition.x;
    out->position[1] = world.worldPosition.y;
    out->position[2] = world.worldPosition.z;
    out->yaw = std::hypot(forward.x, forward.z) > 1.0e-4F ? std::atan2(forward.x, forward.z) : 0.0F;
    return AE_OK;
}

AeResult SetPose(const AeHost*, const std::uint64_t entity, const AeCharacterPose* pose) {
    const Bound bound = Current();
    const Scene::Entity character = Unpack(entity);
    if (pose == nullptr || !Finite(pose->yaw) || !Finite(pose->position[0]) || !Finite(pose->position[1]) ||
        !Finite(pose->position[2]) || std::abs(pose->position[0]) > kMaximumDistance ||
        std::abs(pose->position[1]) > kMaximumDistance || std::abs(pose->position[2]) > kMaximumDistance) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (!IsCharacterIn(bound, character) || bound.sceneGraph == nullptr) {
        return AE_ERR_NOT_FOUND;
    }
    if (bound.entities->HasComponent<Scene::HierarchyComponent>(character) &&
        bound.entities->GetComponent<Scene::HierarchyComponent>(character).parent != Scene::kInvalidEntity) {
        return AE_ERR_UNSUPPORTED;
    }
    Scene::TransformComponent local = bound.entities->GetComponent<Scene::TransformComponent>(character);
    // Rotating -Z by phi about +Y gives (-sin phi, 0, -cos phi): facing `yaw` takes phi = yaw + pi.
    const float phi = pose->yaw + std::numbers::pi_v<float>;
    Math::Quaternion rotation{};
    if (!Math::TryMakeAxisAngle(Math::Vector3{0.0F, 1.0F, 0.0F}, phi, rotation)) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    local.localPosition = Math::Vector3{pose->position[0], pose->position[1], pose->position[2]};
    local.localRotation = rotation;
    local.localEulerRadians = Math::Vector3{0.0F, phi, 0.0F};
    return bound.sceneGraph->TryTeleportLocalTransform(*bound.entities, character, local) ? AE_OK : AE_ERR_FAILED;
}

AeResult PlayClip(const AeHost*, const std::uint64_t entity, const AeCharacterClipRequest* request) {
    const Bound bound = Current();
    const Scene::Entity character = Unpack(entity);
    if (request == nullptr || request->clip == 0U || !std::isfinite(request->timeSeconds) || request->timeSeconds < 0.0 ||
        !Finite(request->speed) || std::abs(request->speed) > kMaximumSpeed || !Finite(request->fadeSeconds) ||
        request->fadeSeconds < 0.0F || request->fadeSeconds > kMaximumFadeSeconds) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (!IsCharacterIn(bound, character)) {
        return AE_ERR_NOT_FOUND;
    }
    Scene::AnimationHostClip& host = bound.entities->GetComponent<Scene::AnimationGraphComponent>(character).hostClip;
    host.playRequested = true;
    host.releaseRequested = false;
    host.clip = Asset::AssetGuid{request->clip};
    host.timeSeconds = request->timeSeconds;
    host.speed = request->speed;
    host.loop = request->loop != 0;
    host.fadeSeconds = request->fadeSeconds;
    return AE_OK;
}

AeResult ReleaseClip(const AeHost*, const std::uint64_t entity, const float fadeSeconds) {
    const Bound bound = Current();
    const Scene::Entity character = Unpack(entity);
    if (!Finite(fadeSeconds) || fadeSeconds < 0.0F || fadeSeconds > kMaximumFadeSeconds) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (!IsCharacterIn(bound, character)) {
        return AE_ERR_NOT_FOUND;
    }
    Scene::AnimationHostClip& host = bound.entities->GetComponent<Scene::AnimationGraphComponent>(character).hostClip;
    if (host.playRequested) {
        host = Scene::AnimationHostClip{}; // asked and let go before it was taken: it never played
        return AE_OK;
    }
    host.releaseRequested = host.active && !host.releasing;
    host.releaseSeconds = fadeSeconds;
    return AE_OK;
}

AeResult ClipState(const AeHost*, const std::uint64_t entity, AeCharacterClipState* out) {
    const Bound bound = Current();
    const Scene::Entity character = Unpack(entity);
    if (out == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (!IsCharacterIn(bound, character)) {
        return AE_ERR_NOT_FOUND;
    }
    const Scene::AnimationHostClip& host = bound.entities->GetComponent<Scene::AnimationGraphComponent>(character).hostClip;
    out->active = host.active || host.playRequested ? 1 : 0;
    out->atEnd = host.atEnd ? 1 : 0;
    out->clip = host.playRequested ? host.clip.value : host.playing.value;
    out->timeSeconds = host.playRequested ? host.timeSeconds : host.playingTimeSeconds;
    out->weight = host.playRequested ? 0.0F : host.weight;
    return AE_OK;
}

const AeCharacterService kTable{
    {static_cast<std::uint32_t>(sizeof(AeCharacterService)), 1U},
    &IsCharacter,
    &Pose,
    &SetPose,
    &PlayClip,
    &ReleaseClip,
    &ClipState,
};

} // namespace

const AeCharacterService* CharacterServiceTable() noexcept {
    return &kTable;
}

void BindCharacters(Scene::IEntityManager* entities, Scene::ISceneGraph* sceneGraph) {
    std::scoped_lock lock(g_mutex);
    g_bound = Bound{entities, sceneGraph};
    BindRagdollWorld(entities);
}

void UnbindCharacters(const Scene::IEntityManager* entities) {
    std::scoped_lock lock(g_mutex);
    if (g_bound.entities == entities) {
        g_bound = Bound{};
    }
    UnbindRagdollWorld(entities);
}

} // namespace AE::PluginRuntime
