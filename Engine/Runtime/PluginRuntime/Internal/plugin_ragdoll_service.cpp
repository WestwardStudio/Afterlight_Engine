// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_runtime_internal.h"

#include "hierarchy_component.h"
#include "i_entity_manager.h"
#include "ragdoll_3d.h"

#include <cmath>
#include <mutex>

namespace AE::PluginRuntime {

namespace {

constexpr float kMaximumVelocity = 100.0F;

std::mutex g_mutex;
Scene::IEntityManager* g_entities = nullptr;

[[nodiscard]] Scene::IEntityManager* Current() {
    std::scoped_lock lock(g_mutex);
    return g_entities;
}

[[nodiscard]] Scene::Entity Unpack(const std::uint64_t entity) noexcept {
    return Scene::Entity{static_cast<std::uint32_t>(entity & 0xFFFFFFFFU), static_cast<std::uint32_t>(entity >> 32U)};
}

/// The Ragdoll3D of a character: its own, or the first in its subtree.
[[nodiscard]] Scene::Entity FindRagdoll(Scene::IEntityManager& entities, const Scene::Entity character) {
    if (!entities.IsAlive(character)) {
        return Scene::kInvalidEntity;
    }
    if (entities.HasComponent<Scene::Ragdoll3DComponent>(character)) {
        return character;
    }
    Scene::Entity found = Scene::kInvalidEntity;
    entities.ForEach<Scene::Ragdoll3DComponent>([&](const Scene::Entity candidate, Scene::Ragdoll3DComponent&) {
        if (found != Scene::kInvalidEntity) {
            return;
        }
        Scene::Entity cursor = candidate;
        for (std::size_t depth = 0U; depth < 64U && cursor != Scene::kInvalidEntity; ++depth) {
            if (cursor == character) {
                found = candidate;
                return;
            }
            cursor = entities.HasComponent<Scene::HierarchyComponent>(cursor) ? entities.GetComponent<Scene::HierarchyComponent>(cursor).parent
                                                                              : Scene::kInvalidEntity;
        }
    });
    return found;
}

std::uint32_t HasRagdoll(const AeHost*, const std::uint64_t entity) {
    Scene::IEntityManager* entities = Current();
    return entities != nullptr && FindRagdoll(*entities, Unpack(entity)) != Scene::kInvalidEntity ? 1U : 0U;
}

AeResult Activate(const AeHost*, const std::uint64_t entity, const AeRagdollRequest* request) {
    if (request == nullptr || request->structSize < sizeof(AeRagdollRequest) || !std::isfinite(request->velocity[0]) ||
        !std::isfinite(request->velocity[1]) || !std::isfinite(request->velocity[2])) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    const Math::Vector3 velocity{request->velocity[0], request->velocity[1], request->velocity[2]};
    if (std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z) > kMaximumVelocity) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    Scene::IEntityManager* entities = Current();
    const Scene::Entity ragdoll = entities != nullptr ? FindRagdoll(*entities, Unpack(entity)) : Scene::kInvalidEntity;
    if (ragdoll == Scene::kInvalidEntity) {
        return AE_ERR_NOT_FOUND;
    }
    const Scene::RagdollMode mode = request->powered != 0 ? Scene::RagdollMode::Active : Scene::RagdollMode::Simulating;
    return Scene::ActivateRagdoll(*entities, ragdoll, mode, velocity) ? AE_OK : AE_ERR_FAILED;
}

AeResult Recover(const AeHost*, const std::uint64_t entity) {
    Scene::IEntityManager* entities = Current();
    const Scene::Entity ragdoll = entities != nullptr ? FindRagdoll(*entities, Unpack(entity)) : Scene::kInvalidEntity;
    if (ragdoll == Scene::kInvalidEntity) {
        return AE_ERR_NOT_FOUND;
    }
    return Scene::BeginRagdollRecovery(*entities, ragdoll) ? AE_OK : AE_ERR_FAILED;
}

AeResult Release(const AeHost*, const std::uint64_t entity) {
    Scene::IEntityManager* entities = Current();
    const Scene::Entity ragdoll = entities != nullptr ? FindRagdoll(*entities, Unpack(entity)) : Scene::kInvalidEntity;
    if (ragdoll == Scene::kInvalidEntity) {
        return AE_ERR_NOT_FOUND;
    }
    return Scene::DeactivateRagdoll(*entities, ragdoll) ? AE_OK : AE_ERR_FAILED;
}

AeResult State(const AeHost*, const std::uint64_t entity, AeRagdollState* out) {
    if (out == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    Scene::IEntityManager* entities = Current();
    const Scene::Entity ragdoll = entities != nullptr ? FindRagdoll(*entities, Unpack(entity)) : Scene::kInvalidEntity;
    if (ragdoll == Scene::kInvalidEntity) {
        return AE_ERR_NOT_FOUND;
    }
    const bool active = Scene::IsRagdollActive(*entities, ragdoll);
    out->active = active ? 1 : 0;
    out->atRest = active && entities->GetComponent<Scene::Ragdoll3DComponent>(ragdoll).solver.IsSleeping() ? 1 : 0;
    return AE_OK;
}

const AeRagdollService kTable{
    {static_cast<std::uint32_t>(sizeof(AeRagdollService)), 1U},
    &HasRagdoll,
    &Activate,
    &Recover,
    &Release,
    &State,
};

} // namespace

const AeRagdollService* RagdollServiceTable() noexcept {
    return &kTable;
}

void BindRagdollWorld(Scene::IEntityManager* entities) {
    std::scoped_lock lock(g_mutex);
    g_entities = entities;
}

void UnbindRagdollWorld(const Scene::IEntityManager* entities) {
    std::scoped_lock lock(g_mutex);
    if (g_entities == entities) {
        g_entities = nullptr;
    }
}

} // namespace AE::PluginRuntime
