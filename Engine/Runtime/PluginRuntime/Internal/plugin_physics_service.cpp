// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_runtime_internal.h"

#include "i_raycast_system.h"
#include "plugin_services_runtime.h"
#include "shape_cast_system.h"

#include <cmath>
#include <mutex>

namespace AE::PluginRuntime {

namespace {

struct Bound final {
    Scene::IEntityManager* entities = nullptr;
    const Physics::IRaycastSystem* raycast = nullptr;
};

std::mutex g_mutex;
Bound g_bound;

Bound Current() {
    std::scoped_lock lock(g_mutex);
    return g_bound;
}

[[nodiscard]] bool Finite(const float* values, const int count) noexcept {
    for (int i = 0; i < count; ++i) {
        if (!std::isfinite(values[i])) {
            return false;
        }
    }
    return true;
}

/// A usable query: finite origin and direction, a direction that has a length, and non-negative extents.
[[nodiscard]] bool Usable(const float origin[3], const float direction[3], const float maxDistance, const float radius,
                          const float height, Math::Ray& ray) noexcept {
    if (origin == nullptr || direction == nullptr || !Finite(origin, 3) || !Finite(direction, 3) ||
        !std::isfinite(maxDistance) || !std::isfinite(radius) || !std::isfinite(height) || maxDistance < 0.0F ||
        radius < 0.0F || height < 0.0F) {
        return false;
    }
    const float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
    if (length <= 1.0e-6F) {
        return false;
    }
    ray.origin = Math::Vector3{origin[0], origin[1], origin[2]};
    ray.direction = Math::Vector3{direction[0] / length, direction[1] / length, direction[2] / length};
    return true;
}

[[nodiscard]] std::uint64_t PackEntity(const Scene::Entity entity) noexcept {
    return (static_cast<std::uint64_t>(entity.generation) << 32U) | static_cast<std::uint64_t>(entity.index);
}

void Fill(AePhysicsHit& out, const Scene::Entity entity, const Math::Vector3& point, const Math::Vector3& normal,
          const float distance, const bool conservative) noexcept {
    out.entity = PackEntity(entity);
    out.point[0] = point.x;
    out.point[1] = point.y;
    out.point[2] = point.z;
    out.normal[0] = normal.x;
    out.normal[1] = normal.y;
    out.normal[2] = normal.z;
    out.distance = distance;
    out.flags = (conservative ? AE_PHYSICS_HIT_CONSERVATIVE : 0U) |
                (normal.x == 0.0F && normal.y == 0.0F && normal.z == 0.0F ? AE_PHYSICS_HIT_STARTED_INSIDE : 0U);
}

std::uint32_t Raycast(const AeHost*, const float origin[3], const float direction[3], const float maxDistance,
                      const std::uint32_t layerMask, AePhysicsHit* hit) {
    const Bound bound = Current();
    Math::Ray ray;
    if (bound.entities == nullptr || bound.raycast == nullptr || hit == nullptr ||
        !Usable(origin, direction, maxDistance, 0.0F, 0.0F, ray)) {
        return 0U;
    }
    Physics::RaycastQuery query;
    query.ray = ray;
    query.maxDistance = maxDistance;
    query.layerMask = layerMask;
    const std::optional<Physics::RaycastHit> found = bound.raycast->Raycast(*bound.entities, query);
    if (!found) {
        return 0U;
    }
    Fill(*hit, found->entity, found->point, found->normal, found->distance, false);
    return 1U;
}

std::uint32_t SphereCast(const AeHost*, const float origin[3], const float direction[3], const float radius,
                         const float maxDistance, const std::uint32_t layerMask, AePhysicsHit* hit) {
    const Bound bound = Current();
    Physics::SphereCastQuery query;
    if (bound.entities == nullptr || hit == nullptr || !Usable(origin, direction, maxDistance, radius, 0.0F, query.ray)) {
        return 0U;
    }
    query.radius = radius;
    query.maxDistance = maxDistance;
    query.layerMask = layerMask;
    const std::optional<Physics::SphereCastHit> found = Physics::ShapeCastSystem::SphereCast(*bound.entities, query);
    if (!found) {
        return 0U;
    }
    Fill(*hit, found->entity, found->center, found->normal, found->distance, false);
    return 1U;
}

std::uint32_t CapsuleCast(const AeHost*, const float origin[3], const float direction[3], const float radius,
                          const float height, const float maxDistance, const std::uint32_t layerMask, AePhysicsHit* hit) {
    const Bound bound = Current();
    Physics::CapsuleCastQuery query;
    if (bound.entities == nullptr || hit == nullptr || !Usable(origin, direction, maxDistance, radius, height, query.ray)) {
        return 0U;
    }
    query.radius = radius;
    query.height = height;
    query.maxDistance = maxDistance;
    query.layerMask = layerMask;
    const std::optional<Physics::CapsuleCastHit> found = Physics::ShapeCastSystem::CapsuleCast(*bound.entities, query);
    if (!found) {
        return 0U;
    }
    Fill(*hit, found->entity, found->center, found->normal, found->distance, true);
    return 1U;
}

const AePhysicsService kTable{
    {static_cast<std::uint32_t>(sizeof(AePhysicsService)), 1U},
    &Raycast,
    &SphereCast,
    &CapsuleCast,
};

} // namespace

const AePhysicsService* PhysicsServiceTable() noexcept {
    return &kTable;
}

void BindPhysics(Scene::IEntityManager* entities, const Physics::IRaycastSystem* raycast) {
    std::scoped_lock lock(g_mutex);
    g_bound = Bound{entities, raycast};
}

void UnbindPhysics(const Scene::IEntityManager* entities) {
    std::scoped_lock lock(g_mutex);
    if (g_bound.entities == entities) {
        g_bound = Bound{};
    }
}

} // namespace AE::PluginRuntime
